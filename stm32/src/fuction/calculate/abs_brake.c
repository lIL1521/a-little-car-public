/*
 * ABS 点刹 + 反向切换 (纯 C)
 * - 无 HAL/Arduino/FreeRTOS 依赖, 可在 native 环境单测
 * - 方向与速度反馈由调用方注入; 本模块只做状态机与点刹波形
 * - 具体参数(频率/占空/衰减)为估算默认值, 上车后按实测定标
 */
#include "calc/abs_brake.h"
#include "calc/calc_guard.h"

#include <stdint.h>
#include <string.h>

/* ── 默认参数 (待实测标定) ── */
static void abs_config_defaults(AbsBrakeConfig_t *c)
{
    c->v_stop_mps       = 0.10f;
    c->v_max_mps        = 1.00f;
    c->freq_min_hz      = 4.0f;
    c->freq_max_hz      = 16.0f;
    c->duty_min         = 0.20f;
    c->duty_max         = 0.80f;
    c->duty_decay_per_s = 0.25f;
    c->duty_floor       = 0.30f;
    c->on_ratio         = 0.50f;
    c->min_pulse_s      = 0.02f;
    c->timeout_s        = 3.00f;
    c->confirm_s        = 1.00f;
    c->hold_duty        = 0.00f;
}

/* 非法/零字段兜底: 允许调用方只覆盖关心的字段 */
static void abs_config_sanitize(AbsBrakeConfig_t *c)
{
    AbsBrakeConfig_t d;

    abs_config_defaults(&d);

    if (!calc_is_finite(c->v_stop_mps) || c->v_stop_mps < 0.0f)
        c->v_stop_mps = d.v_stop_mps;
    if (!calc_is_finite(c->v_max_mps) || c->v_max_mps <= c->v_stop_mps)
        c->v_max_mps = (d.v_max_mps > c->v_stop_mps) ? d.v_max_mps
                                                    : c->v_stop_mps * 2.0f;

    if (!calc_is_finite(c->freq_min_hz) || c->freq_min_hz <= 0.0f)
        c->freq_min_hz = d.freq_min_hz;
    if (!calc_is_finite(c->freq_max_hz) || c->freq_max_hz < c->freq_min_hz)
        c->freq_max_hz = c->freq_min_hz;

    if (!calc_is_finite(c->duty_min) || c->duty_min < 0.0f)
        c->duty_min = d.duty_min;
    if (!calc_is_finite(c->duty_max) || c->duty_max < 0.0f)
        c->duty_max = d.duty_max;
    c->duty_min = calc_clampf(c->duty_min, 0.0f, 1.0f);
    c->duty_max = calc_clampf(c->duty_max, 0.0f, 1.0f);
    if (c->duty_max < c->duty_min)
    {
        float t = c->duty_max;
        c->duty_max = c->duty_min;
        c->duty_min = t;
    }

    if (!calc_is_finite(c->duty_decay_per_s) || c->duty_decay_per_s < 0.0f)
        c->duty_decay_per_s = 0.0f;
    if (!calc_is_finite(c->duty_floor))
        c->duty_floor = d.duty_floor;
    c->duty_floor = calc_clampf(c->duty_floor, 0.0f, 1.0f);

    if (!calc_is_finite(c->on_ratio))
        c->on_ratio = d.on_ratio;
    c->on_ratio = calc_clampf(c->on_ratio, 0.05f, 0.95f);

    if (!calc_is_finite(c->min_pulse_s) || c->min_pulse_s < 0.0f)
        c->min_pulse_s = d.min_pulse_s;

    if (!calc_is_finite(c->timeout_s) || c->timeout_s <= 0.0f)
        c->timeout_s = d.timeout_s;
    if (!calc_is_finite(c->confirm_s) || c->confirm_s < 0.0f)
        c->confirm_s = d.confirm_s;

    if (!calc_is_finite(c->hold_duty))
        c->hold_duty = d.hold_duty;
    c->hold_duty = calc_clampf(c->hold_duty, -1.0f, 1.0f);
}

void abs_brake_reset(AbsBrakeCtx_t *s)
{
    if (s == NULL)
        return;

    s->state           = ABS_IDLE;
    s->brake_dir       = 0;
    s->last_target_dir = 0;
    s->phase_s         = 0.0f;
    s->elapsed_s       = 0.0f;
    s->rev_confirm_s   = 0.0f;
    s->duty_scale      = 1.0f;
}

void abs_brake_init(AbsBrakeCtx_t *s, const AbsBrakeConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    if (cfg != NULL)
        s->cfg = *cfg;
    else
        abs_config_defaults(&s->cfg);
    abs_config_sanitize(&s->cfg);

    abs_brake_reset(s);
}

/* 开始一次点刹 */
static void abs_brake_begin(AbsBrakeCtx_t *s, int8_t brake_dir)
{
    s->state         = ABS_BRAKING;
    s->brake_dir     = brake_dir;
    s->phase_s       = 0.0f;
    s->elapsed_s     = 0.0f;
    s->rev_confirm_s = 0.0f;
    s->duty_scale    = 1.0f;
}

/* 输出一个点刹周期内的瞬时占空: 通断比固定, 周期随速度变化 */
static float abs_brake_pulse(AbsBrakeCtx_t *s, float v, float dt_s)
{
    float span = s->cfg.v_max_mps - s->cfg.v_stop_mps;
    float t    = (span > 0.0f) ? calc_clampf((v - s->cfg.v_stop_mps) / span, 0.0f, 1.0f)
                               : 0.0f;
    float f        = s->cfg.freq_min_hz + t * (s->cfg.freq_max_hz - s->cfg.freq_min_hz);
    float period   = 1.0f / f;
    float on_time  = period * s->cfg.on_ratio;
    float mag;

    if (on_time < s->cfg.min_pulse_s)
        on_time = s->cfg.min_pulse_s;
    if ((period - on_time) < s->cfg.min_pulse_s)
        on_time = period - s->cfg.min_pulse_s;
    if (on_time < 0.0f)
        on_time = 0.0f;

    s->phase_s += dt_s;
    while (s->phase_s >= period)
        s->phase_s -= period;

    mag = s->cfg.duty_min + t * (s->cfg.duty_max - s->cfg.duty_min);
    mag = calc_clampf(mag * s->duty_scale, 0.0f, 1.0f);

    return (s->phase_s < on_time) ? ((float)s->brake_dir * mag) : 0.0f;
}

float abs_brake_update(AbsBrakeCtx_t *s,
                       int8_t target_dir,
                       float target_mag,
                       int8_t cur_dir,
                       float cur_speed_mps,
                       float dt_s,
                       bool *ok)
{
    float v;
    float direct;
    bool  speed_known;

    if (ok != NULL)
        *ok = false;
    if (s == NULL || !calc_is_finite(target_mag) ||
        !calc_is_finite(cur_speed_mps) || !calc_is_finite(dt_s) || dt_s <= 0.0f)
        return 0.0f;

    target_dir = (int8_t)calc_signf((float)target_dir);
    cur_dir    = (int8_t)calc_signf((float)cur_dir);
    target_mag = calc_clampf(target_mag, 0.0f, 1.0f);
    if (target_dir == 0)
        target_mag = 0.0f;

    speed_known = (cur_speed_mps >= 0.0f);
    v = speed_known ? calc_absf(cur_speed_mps) : (s->cfg.v_max_mps * 0.5f);
    direct = (float)target_dir * target_mag;

    switch (s->state)
    {
    case ABS_BRAKING:
        /* 刹车启动后指令翻回原方向: 需持续 confirm_s 才终止, 抑制抖动误判 */
        if ((target_dir != 0) && (target_dir == -s->brake_dir))
        {
            s->rev_confirm_s += dt_s;
            if (s->rev_confirm_s >= s->cfg.confirm_s)
            {
                abs_brake_reset(s);
                s->last_target_dir = target_dir;
                if (ok != NULL)
                    *ok = true;
                return direct;
            }
        }
        else
        {
            s->rev_confirm_s = 0.0f;
        }

        s->elapsed_s += dt_s;
        if (s->elapsed_s >= s->cfg.timeout_s)
        {
            s->state = ABS_TIMEOUT;   /* 堵转/打滑: 撤力, 等待目标变化 */
            if (ok != NULL)
                *ok = true;
            return 0.0f;
        }

        /* 低速断开刹车: 达到停止阈值后不再点刹 */
        if (speed_known && (v < s->cfg.v_stop_mps))
        {
            if (target_dir != 0)
            {
                s->state = ABS_IDLE;  /* 减速完成, 立即换向 */
                s->last_target_dir = target_dir;
                if (ok != NULL)
                    *ok = true;
                return direct;
            }
            s->state = ABS_HOLD;      /* 零指令: 停稳保持, 保证静止 */
            if (ok != NULL)
                *ok = true;
            return s->cfg.hold_duty;
        }

        s->duty_scale = calc_clampf(1.0f - s->cfg.duty_decay_per_s * s->elapsed_s,
                                    s->cfg.duty_floor, 1.0f);
        if (ok != NULL)
            *ok = true;
        return abs_brake_pulse(s, v, dt_s);

    case ABS_TIMEOUT:
        /* 目标不再要求反向(与制动方向同侧)时解除, 否则保持撤力 */
        if (target_dir != s->brake_dir)
        {
            s->state = ABS_IDLE;
            s->last_target_dir = target_dir;
            if (ok != NULL)
                *ok = true;
            return direct;
        }
        if (ok != NULL)
            *ok = true;
        return 0.0f;

    case ABS_HOLD:
        if (target_dir != 0)
        {
            s->state = ABS_IDLE;
            s->last_target_dir = target_dir;
            if (ok != NULL)
                *ok = true;
            return direct;
        }
        if (ok != NULL)
            *ok = true;
        return s->cfg.hold_duty;

    case ABS_IDLE:
    default:
        break;
    }

    /* ── ABS_IDLE: 判定直通 / 触发刹车 ── */
    {
        int8_t moving_dir = cur_dir;
        bool   moving;

        if ((moving_dir == 0) && speed_known && (v > s->cfg.v_stop_mps))
            moving_dir = s->last_target_dir;   /* 无方向反馈时按上一条指令估计 */
        moving = (moving_dir != 0);

        /* 零指令: 仍在动则刹停, 已静止则保持 */
        if (target_dir == 0)
        {
            if (!moving)
            {
                s->state = ABS_HOLD;
                if (ok != NULL)
                    *ok = true;
                return s->cfg.hold_duty;
            }
            abs_brake_begin(s, (int8_t)-moving_dir);
            if (ok != NULL)
                *ok = true;
            return abs_brake_pulse(s, v, dt_s);
        }

        /* 指令方向与当前转动方向相反: 先点刹再换向 */
        if (moving && (moving_dir != target_dir))
        {
            abs_brake_begin(s, (int8_t)-moving_dir);
            if (ok != NULL)
                *ok = true;
            return abs_brake_pulse(s, v, dt_s);
        }

        s->last_target_dir = target_dir;
        if (ok != NULL)
            *ok = true;
        return direct;
    }
}

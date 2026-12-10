/*
 * 霍尔轮速估计 (纯 C)
 * - 单轮一路: 计数增量 -> 线速度 -> 一维卡尔曼
 * - 低速低分辨率霍尔: 观测值跳变由卡尔曼平滑, 匀速模型下无脉冲时保持估计
 */
#include "calc/wheel_speed_calc.h"
#include "calc/calc_guard.h"

#include <string.h>

static void wheel_speed_defaults(WheelSpeedConfig_t *c)
{
    c->encoder_cpr           = 44.0f;   /* JGB37-520 四倍频后, 待实测 */
    c->gear_ratio            = 18.8f;
    c->wheel_circumference_m = 0.204f;  /* 65mm 轮径, 待实测 */
    c->max_speed_mps         = 1.5f;
    c->kf_q                  = 1e-4f;
    c->kf_r                  = 1e-2f;
}

static bool wheel_speed_config_ok(const WheelSpeedConfig_t *c)
{
    return c != NULL &&
           calc_is_finite(c->encoder_cpr) && c->encoder_cpr > 0.0f &&
           calc_is_finite(c->gear_ratio) && c->gear_ratio > 0.0f &&
           calc_is_finite(c->wheel_circumference_m) && c->wheel_circumference_m > 0.0f;
}

void wheel_speed_reset(WheelSpeedState_t *s)
{
    if (s == NULL)
        return;
    s->v_mps     = 0.0f;
    s->v_raw_mps = 0.0f;
    s->p_var     = 0.0f;
    s->ready     = false;
    s->valid     = false;
}

void wheel_speed_init(WheelSpeedState_t *s, const WheelSpeedConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    if (cfg != NULL)
        s->cfg = *cfg;
    else
        wheel_speed_defaults(&s->cfg);

    /* 零/非法字段兜底为默认值 */
    {
        WheelSpeedConfig_t d;
        wheel_speed_defaults(&d);

        if (!calc_is_finite(s->cfg.encoder_cpr) || s->cfg.encoder_cpr <= 0.0f)
            s->cfg.encoder_cpr = d.encoder_cpr;
        if (!calc_is_finite(s->cfg.gear_ratio) || s->cfg.gear_ratio <= 0.0f)
            s->cfg.gear_ratio = d.gear_ratio;
        if (!calc_is_finite(s->cfg.wheel_circumference_m) ||
            s->cfg.wheel_circumference_m <= 0.0f)
            s->cfg.wheel_circumference_m = d.wheel_circumference_m;
        if (!calc_is_finite(s->cfg.max_speed_mps) || s->cfg.max_speed_mps < 0.0f)
            s->cfg.max_speed_mps = d.max_speed_mps;
        if (!calc_is_finite(s->cfg.kf_q) || s->cfg.kf_q < 0.0f)
            s->cfg.kf_q = d.kf_q;
        if (!calc_is_finite(s->cfg.kf_r) || s->cfg.kf_r <= 0.0f)
            s->cfg.kf_r = d.kf_r;
    }

    wheel_speed_reset(s);
}

bool wheel_speed_update(WheelSpeedState_t *s,
                        int32_t delta_counts,
                        float dt_s,
                        float *v_mps)
{
    float m_per_count;
    float z;
    float p;
    float k;

    if (s != NULL)
        s->valid = false;

    if (s == NULL || v_mps == NULL || !wheel_speed_config_ok(&s->cfg) ||
        !calc_is_finite(dt_s) || dt_s <= 0.0f)
        return false;

    /* counts -> m: 每计数弧长 */
    m_per_count = s->cfg.wheel_circumference_m /
                  (s->cfg.encoder_cpr * s->cfg.gear_ratio);
    z = (float)delta_counts * m_per_count / dt_s;

    if (s->cfg.max_speed_mps > 0.0f)
        z = calc_clampf(z, -s->cfg.max_speed_mps, s->cfg.max_speed_mps);

    s->v_raw_mps = z;

    if (!s->ready)
    {
        /* 首帧: 观测值初始化, 初方差取观测噪声 */
        s->v_mps = z;
        s->p_var = s->cfg.kf_r;
        s->ready = true;
    }
    else
    {
        /* 匀速模型: 状态不变, 方差增长 */
        p = s->p_var + s->cfg.kf_q;
        k = p / (p + s->cfg.kf_r);
        s->v_mps += k * (z - s->v_mps);
        s->p_var = (1.0f - k) * p;
    }

    if (s->cfg.max_speed_mps > 0.0f)
        s->v_mps = calc_clampf(s->v_mps, -s->cfg.max_speed_mps, s->cfg.max_speed_mps);

    /* 静止吸附: 观测为零且估计极小时归零, 避免噪声积分 */
    if ((delta_counts == 0) && (calc_absf(s->v_mps) < 1e-3f))
        s->v_mps = 0.0f;

    if (!calc_is_finite(s->v_mps) || !calc_is_finite(s->p_var))
    {
        wheel_speed_reset(s);
        return false;
    }

    s->valid = true;
    *v_mps = s->v_mps;
    return true;
}

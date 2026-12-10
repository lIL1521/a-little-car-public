/*
 * 车身稳定 + 堵转保护 (纯 C)
 * - 稳定律: yaw_rate/roll 线性反馈 -> steer_trim, 输出低通
 * - 门控: IMU 无效或龄期超限 -> trim 立即归零 (不经低通)
 * - 堵转: 电流/轮速/占空三条件持续成立 -> FAULT 标志
 */
#include "calc/stability_calc.h"
#include "calc/calc_guard.h"

#include <string.h>

void stability_calc_init(StabilityCtx_t *s, const StabilityConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    if (cfg != NULL)
        s->cfg = *cfg;
    else
    {
        s->cfg.k_yaw         = 0.05f;
        s->cfg.k_roll        = 0.05f;
        s->cfg.trim_limit    = 0.20f;
        s->cfg.lpf_alpha     = 0.70f;
        s->cfg.imu_max_age_s = 0.60f;
    }

    if (!calc_is_finite(s->cfg.k_yaw) || s->cfg.k_yaw < 0.0f)
        s->cfg.k_yaw = 0.05f;
    if (!calc_is_finite(s->cfg.k_roll) || s->cfg.k_roll < 0.0f)
        s->cfg.k_roll = 0.05f;
    if (!calc_is_finite(s->cfg.trim_limit) || s->cfg.trim_limit <= 0.0f)
        s->cfg.trim_limit = 0.2f;
    s->cfg.lpf_alpha = calc_clampf(
        calc_is_finite(s->cfg.lpf_alpha) ? s->cfg.lpf_alpha : 0.7f, 0.0f, 1.0f);
    if (!calc_is_finite(s->cfg.imu_max_age_s) || s->cfg.imu_max_age_s <= 0.0f)
        s->cfg.imu_max_age_s = 0.6f;

    stability_calc_reset(s);
    s->enabled = true;   /* 稳定律已实现; 无 IMU 时被门控归零 */
}

void stability_calc_reset(StabilityCtx_t *s)
{
    if (s == NULL)
        return;
    s->trim_lpf = 0.0f;
}

void stability_calc_update(StabilityCtx_t *s,
                           const StabilityInput_t *in,
                           float dt_s,
                           StabilityOutput_t *out,
                           bool *ok)
{
    bool  fresh;
    float target;

    if (ok != NULL)
        *ok = false;

    if (out != NULL)
    {
        out->steer_trim = 0.0f;
        out->duty_trim_l = 0.0f;
        out->duty_trim_r = 0.0f;
        out->valid = false;
    }

    if (s == NULL || in == NULL || out == NULL ||
        !calc_is_finite(dt_s) || dt_s <= 0.0f ||
        !calc_is_finite(in->yaw_rate_rps) || !calc_is_finite(in->roll_rad) ||
        !calc_is_finite(in->pitch_rad) || !calc_is_finite(in->speed_mps) ||
        !calc_is_finite(in->imu_age_s))
        return;

    fresh = in->imu_ok && (in->imu_age_s >= 0.0f) &&
            (in->imu_age_s <= s->cfg.imu_max_age_s);

    if (!fresh || !s->enabled)
    {
        /* 严格门控: 过期/无效立即归零, 不让陈旧姿态进入实时轮速环 */
        s->trim_lpf = 0.0f;
        if (ok != NULL)
            *ok = true;
        return;
    }

    target = s->cfg.k_yaw * in->yaw_rate_rps + s->cfg.k_roll * in->roll_rad;
    target = calc_clampf(target, -s->cfg.trim_limit, s->cfg.trim_limit);
    if (!calc_is_finite(target))
    {
        s->trim_lpf = 0.0f;
        if (ok != NULL)
            *ok = true;
        return;
    }

    s->trim_lpf = s->cfg.lpf_alpha * s->trim_lpf +
                  (1.0f - s->cfg.lpf_alpha) * target;
    out->steer_trim = calc_clampf(s->trim_lpf,
                                  -s->cfg.trim_limit, s->cfg.trim_limit);
    out->valid = true;
    if (ok != NULL)
        *ok = true;
}

/* ── 堵转保护 ── */
void stall_guard_reset(StallGuardState_t *s)
{
    if (s == NULL)
        return;
    s->over_s  = 0.0f;
    s->fault   = STAB_FAULT_NONE;
    s->stalled = false;
}

void stall_guard_init(StallGuardState_t *s, const StallGuardConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    if (cfg != NULL)
        s->cfg = *cfg;
    else
    {
        s->cfg.i_stall_a   = 2.5f;
        s->cfg.v_stall_mps = 0.05f;
        s->cfg.duty_min    = 0.20f;
        s->cfg.hold_s      = 0.50f;
    }

    if (!calc_is_finite(s->cfg.i_stall_a) || s->cfg.i_stall_a <= 0.0f)
        s->cfg.i_stall_a = 2.5f;
    if (!calc_is_finite(s->cfg.v_stall_mps) || s->cfg.v_stall_mps < 0.0f)
        s->cfg.v_stall_mps = 0.05f;
    if (!calc_is_finite(s->cfg.duty_min) || s->cfg.duty_min < 0.0f)
        s->cfg.duty_min = 0.20f;
    if (!calc_is_finite(s->cfg.hold_s) || s->cfg.hold_s <= 0.0f)
        s->cfg.hold_s = 0.50f;

    stall_guard_reset(s);
}

uint32_t stall_guard_step(StallGuardState_t *s,
                          float current_a,
                          float speed_mps,
                          float duty_cmd,
                          float dt_s,
                          bool *ok)
{
    bool over;

    if (ok != NULL)
        *ok = false;
    if (s == NULL || !calc_is_finite(current_a) || !calc_is_finite(speed_mps) ||
        !calc_is_finite(duty_cmd) || !calc_is_finite(dt_s) || dt_s <= 0.0f)
        return (s != NULL) ? s->fault : STAB_FAULT_NONE;

    over = (calc_absf(current_a) >= s->cfg.i_stall_a) &&
           (calc_absf(speed_mps) < s->cfg.v_stall_mps) &&
           (calc_absf(duty_cmd) >= s->cfg.duty_min);

    if (over)
    {
        s->over_s += dt_s;
        if (s->over_s >= s->cfg.hold_s)
        {
            s->stalled = true;
            s->fault   = STAB_FAULT_STALL;
        }
    }
    else
    {
        s->over_s  = 0.0f;
        s->stalled = false;
        s->fault   = STAB_FAULT_NONE;
    }

    if (ok != NULL)
        *ok = true;
    return s->fault;
}

/*
 * 通用 PID (纯 C)
 */
#include "calc/pid_calc.h"
#include "calc/calc_guard.h"

#include <math.h>
#include <string.h>

void pid_calc_reset(PidCalcState_t *s)
{
    if (s == NULL)
        return;

    s->integral  = 0.0f;
    s->prev_meas = 0.0f;
    s->deriv     = 0.0f;
    s->first     = true;
}

void pid_calc_init(PidCalcState_t *s, const PidCalcConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));

    if (cfg != NULL)
        s->cfg = *cfg;

    if (!calc_is_finite(s->cfg.kp)) s->cfg.kp = 0.0f;
    if (!calc_is_finite(s->cfg.ki)) s->cfg.ki = 0.0f;
    if (!calc_is_finite(s->cfg.kd)) s->cfg.kd = 0.0f;
    if (!calc_is_finite(s->cfg.out_min)) s->cfg.out_min = 0.0f;
    if (!calc_is_finite(s->cfg.out_max)) s->cfg.out_max = 0.0f;
    if (s->cfg.out_max < s->cfg.out_min)
    {
        float t = s->cfg.out_max;
        s->cfg.out_max = s->cfg.out_min;
        s->cfg.out_min = t;
    }
    if (!calc_is_finite(s->cfg.integral_limit) || s->cfg.integral_limit < 0.0f)
        s->cfg.integral_limit = 0.0f;
    s->cfg.deriv_lpf_alpha = calc_clampf(s->cfg.deriv_lpf_alpha, 0.0f, 1.0f);

    pid_calc_reset(s);
}

float pid_calc_step(PidCalcState_t *s,
                    float setpoint,
                    float meas,
                    float dt_s,
                    bool *ok)
{
    float err;
    float p;
    float d_raw;
    float alpha;
    float i_new;
    float out;

    if (ok != NULL)
        *ok = false;

    if (s == NULL || !calc_is_finite(setpoint) || !calc_is_finite(meas) ||
        !calc_is_finite(dt_s) || dt_s <= 0.0f)
        return 0.0f;

    err = setpoint - meas;
    p   = s->cfg.kp * err;

    /* 微分先行 */
    d_raw = s->first ? 0.0f : (-(meas - s->prev_meas) / dt_s);
    s->prev_meas = meas;
    s->first = false;

    alpha = s->cfg.deriv_lpf_alpha;
    s->deriv = alpha * s->deriv + (1.0f - alpha) * d_raw;

    /* 条件积分: 输出饱和且误差继续推向饱和时暂停积分 */
    i_new = s->integral;
    if (s->cfg.ki != 0.0f)
    {
        float unsat;

        i_new = s->integral + err * dt_s;
        unsat = p + s->cfg.ki * i_new + s->cfg.kd * s->deriv;

        if ((unsat > s->cfg.out_max && err > 0.0f) ||
            (unsat < s->cfg.out_min && err < 0.0f))
        {
            i_new = s->integral;
        }

        if (s->cfg.integral_limit > 0.0f)
        {
            float i_term = s->cfg.ki * i_new;
            if (i_term > s->cfg.integral_limit)
                i_new = s->cfg.integral_limit / s->cfg.ki;
            else if (i_term < -s->cfg.integral_limit)
                i_new = -s->cfg.integral_limit / s->cfg.ki;
        }
    }

    s->integral = i_new;

    out = p + s->cfg.ki * s->integral + s->cfg.kd * s->deriv;
    if (!calc_is_finite(out))
        return 0.0f;

    out = calc_clampf(out, s->cfg.out_min, s->cfg.out_max);

    if (ok != NULL)
        *ok = true;
    return out;
}

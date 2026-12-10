/*
 * 轮速环增量式 PI (纯 C)
 * - ARM 侧: 调用 CMSIS-DSP arm_pid_f32 (内联, 免链接 .a)
 * - 主机侧(native): 用逐字等价的递推公式, 保证测试覆盖真实安全层逻辑
 */
#include "calc/speed_pi_calc.h"
#include "calc/calc_guard.h"

#include <string.h>

/* ── 内核选择 ── */
#if defined(__has_include)
#  if __has_include(<arm_math.h>)
#    include <arm_math.h>
#    define SPEED_PI_HAVE_CMSIS 1
#  endif
#endif
#ifndef SPEED_PI_HAVE_CMSIS
#  define SPEED_PI_HAVE_CMSIS 0
#endif

/* CMSIS 侧布局断言: 允许把本地状态直接交给 arm_pid_f32 */
#if SPEED_PI_HAVE_CMSIS
_Static_assert(sizeof(SpeedPiPidState_t) == sizeof(arm_pid_instance_f32),
               "layout mismatch with arm_pid_instance_f32");
#endif

static void speed_pi_defaults(SpeedPiConfig_t *c)
{
    c->kp              = 0.8f;   /* 由 Kc/Tc 公式初值, 待实车整定 */
    c->ki              = 2.0f;
    c->out_min         = -1.0f;
    c->out_max         = 1.0f;
    c->static_friction = 0.12f;
    c->steer_deadband  = 0.05f;
}

/* 增量式内核: 一步误差 → 未限幅输出 */
static float speed_pi_kernel(SpeedPiState_t *s, float err)
{
#if SPEED_PI_HAVE_CMSIS
    return arm_pid_f32((arm_pid_instance_f32 *)&s->pid, err);
#else
    float out = (s->pid.A0 * err) +
                (s->pid.A1 * s->pid.state[0]) +
                (s->pid.A2 * s->pid.state[1]) +
                s->pid.state[2];

    s->pid.state[1] = s->pid.state[0];
    s->pid.state[0] = err;
    s->pid.state[2] = out;
    return out;
#endif
}

void speed_pi_reset(SpeedPiState_t *s)
{
    if (s == NULL)
        return;
    s->pid.state[0] = 0.0f;
    s->pid.state[1] = 0.0f;
    s->pid.state[2] = 0.0f;
    s->last_out     = 0.0f;
    s->ready        = true;
}

void speed_pi_init(SpeedPiState_t *s, const SpeedPiConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    if (cfg != NULL)
        s->cfg = *cfg;
    else
        speed_pi_defaults(&s->cfg);

    {
        SpeedPiConfig_t d;
        speed_pi_defaults(&d);

        if (!calc_is_finite(s->cfg.kp) || s->cfg.kp < 0.0f)
            s->cfg.kp = d.kp;
        if (!calc_is_finite(s->cfg.ki) || s->cfg.ki < 0.0f)
            s->cfg.ki = 0.0f;            /* 0 = 纯 P, 允许 */
        if (!calc_is_finite(s->cfg.out_min))
            s->cfg.out_min = d.out_min;
        if (!calc_is_finite(s->cfg.out_max))
            s->cfg.out_max = d.out_max;
        if (s->cfg.out_max < s->cfg.out_min)
        {
            float t = s->cfg.out_max;
            s->cfg.out_max = s->cfg.out_min;
            s->cfg.out_min = t;
        }
        if (!calc_is_finite(s->cfg.static_friction) || s->cfg.static_friction < 0.0f)
            s->cfg.static_friction = d.static_friction;
        if (!calc_is_finite(s->cfg.steer_deadband) || s->cfg.steer_deadband < 0.0f)
            s->cfg.steer_deadband = d.steer_deadband;
    }

    /* 增量式系数 */
    s->pid.Kp = s->cfg.kp;
    s->pid.Ki = s->cfg.ki;
    s->pid.Kd = 0.0f;
    s->pid.A0 = s->cfg.kp + s->cfg.ki;
    s->pid.A1 = -s->cfg.kp;
    s->pid.A2 = 0.0f;

    speed_pi_reset(s);
}

float speed_pi_apply_deadband(float x, float deadband)
{
    if (!calc_is_finite(x) || !calc_is_finite(deadband) || deadband < 0.0f)
        return 0.0f;
    if (calc_absf(x) < deadband)
        return 0.0f;
    return x;
}

float speed_pi_step(SpeedPiState_t *s,
                    float setpoint,
                    float meas,
                    float dt_s,
                    bool *ok)
{
    float err;
    float out;

    if (ok != NULL)
        *ok = false;
    if (s == NULL || !s->ready)
        return 0.0f;
    if (!calc_is_finite(setpoint) || !calc_is_finite(meas) ||
        !calc_is_finite(dt_s) || dt_s <= 0.0f)
        return 0.0f;

    err = setpoint - meas;
    if (!calc_is_finite(err))
        return 0.0f;

    out = speed_pi_kernel(s, err);

    /* 静摩擦补偿: 输出非零时叠加偏置, 帮电机越过齿轮箱死区 */
    if (out > 0.0f)
        out += s->cfg.static_friction;
    else if (out < 0.0f)
        out -= s->cfg.static_friction;

    /* 输出限幅; 限幅值回写历史输出 = 抗积分饱和(增量式不会累积过冲) */
    out = calc_clampf(out, s->cfg.out_min, s->cfg.out_max);
    s->pid.state[2] = out;

    if (!calc_is_finite(out))
    {
        speed_pi_reset(s);
        return 0.0f;
    }

    s->last_out = out;
    if (ok != NULL)
        *ok = true;
    return out;
}

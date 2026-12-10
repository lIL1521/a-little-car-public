/*
 * 控制指令下发层
 * - UART 四字段 -> 纵向目标 -> ABS 点刹状态机 -> 差速混控 -> 左右占空
 * - 不触碰 HAL/FreeRTOS; 不自行起任务 (调用方驱动)
 * - 当前未接入主流程, 仅保留入口
 */
#include "cmd_motion_control.h"

#include "open_calc.h"   /* OPEN_CALC_ABS / OPEN_CALC_STABILITY */
#include "calc/calc_guard.h"
#include "calc/motion_calc.h"
#include "calc/speed_pi_calc.h"
#include "calc/stability_calc.h"

#include <string.h>

/* 转向混控系数: 方向盘指令对左右差速的注入比例 (待实测标定) */
#define CMD_MIX_STEER_GAIN   0.5f

static CmdMotionInput_t s_target;
static AbsBrakeCtx_t    s_abs;
static StabilityCtx_t   s_stab;
static StallGuardState_t s_stall;
static SpeedPiState_t   s_pi_l;
static SpeedPiState_t   s_pi_r;
static MotionCalcConfig_t s_motion_cfg;
static bool             s_ready = false;

/* 车辆参数 (待实测替换) */
static void cmd_motion_cfg_defaults(MotionCalcConfig_t *c)
{
    c->gear_ratio            = 18.8f;
    c->encoder_cpr           = 44.0f;
    c->output_circumference_m = 0.204f;
    c->no_load_output_rpm    = 530.0f;
    c->max_count_rate        = 0.0f;
}

void cmd_motion_control_reset(void)
{
    memset(&s_target, 0, sizeof(s_target));
    abs_brake_reset(&s_abs);
    stability_calc_reset(&s_stab);
    stall_guard_reset(&s_stall);
    speed_pi_reset(&s_pi_l);
    speed_pi_reset(&s_pi_r);
}

void cmd_motion_control_init(void)
{
    abs_brake_init(&s_abs, NULL);        /* 默认参数, 后续可换实测标定结构体 */
    stability_calc_init(&s_stab, NULL);
    stall_guard_init(&s_stall, NULL);
    speed_pi_init(&s_pi_l, NULL);
    speed_pi_init(&s_pi_r, NULL);
    cmd_motion_cfg_defaults(&s_motion_cfg);
    cmd_motion_control_reset();
    s_ready = true;
}

void cmd_motion_control_submit(const CmdMotionInput_t *in)
{
    CmdMotionInput_t v;

    if (in == NULL)
        return;

    /* 逐字段守卫: 非法值按 0 处理, 不整帧丢弃 (保持与 UART 现有容错一致) */
    v.speed    = calc_is_finite(in->speed)    ? in->speed    : 0.0f;
    v.speed_x  = calc_is_finite(in->speed_x)  ? in->speed_x  : 0.0f;
    v.speed_y  = calc_is_finite(in->speed_y)  ? in->speed_y  : 0.0f;
    v.steering = calc_is_finite(in->steering) ? in->steering : 0.0f;

    s_target = v;
}

bool cmd_motion_control_update(float dt_s,
                               int8_t cur_dir,
                               float cur_speed_mps,
                               CmdMotionOut_t *out)
{
    float thrust;
    float steer;
    float duty;
    int8_t tdir;
    bool ok = false;
    bool sok = false;
    StabilityInput_t  si;
    StabilityOutput_t so;

    if (!s_ready || out == NULL)
        return false;
    if (!calc_is_finite(dt_s) || dt_s <= 0.0f || !calc_is_finite(cur_speed_mps))
        return false;

    /* 纵向: 沿用 motor_test 的 speed_y 语义 (占空 -1..1) */
    thrust = calc_clampf(s_target.speed_y, -1.0f, 1.0f);
    tdir   = (int8_t)calc_signf(thrust);

    duty = 0.0f;
    ok   = false;
#if OPEN_CALC_ABS
    duty = abs_brake_update(&s_abs, tdir, calc_absf(thrust),
                            cur_dir, cur_speed_mps, dt_s, &ok);
    if (!ok)
        return false;
#else
    duty = calc_absf(thrust);   /* ABS 关闭: 直通 (无反接/驻车点刹) */
    (void)ok;
#endif

    /* 车身稳定: 目前恒 0, 保留接线 */
    memset(&si, 0, sizeof(si));
    memset(&so, 0, sizeof(so));
    si.speed_mps = cur_speed_mps;
    si.dir       = cur_dir;
    si.imu_ok    = false;
#if OPEN_CALC_STABILITY
    stability_calc_update(&s_stab, &si, dt_s, &so, &sok);
#else
    so.steer_trim = 0.0f;
    (void)sok;
#endif

    steer = calc_clampf(s_target.steering + so.steer_trim, -1.0f, 1.0f);
    if (!motion_mix_differential(duty, steer * CMD_MIX_STEER_GAIN,
                                 &out->duty_l, &out->duty_r))
    {
        out->duty_l = duty;
        out->duty_r = duty;
    }

    out->abs_state = s_abs.state;
    out->abs_ok    = true;
    out->steer_trim = 0.0f;
    out->faults = CMD_MOTION_FAULT_NONE;
    out->speed_loop_active = false;
    return true;
}

bool cmd_motion_control_update_fb(const CmdMotionFeedback_t *fb,
                                  float dt_s,
                                  CmdMotionOut_t *out)
{
    CmdMotionOut_t tmp;
    StabilityInput_t si;
    StabilityOutput_t so;
    float v_max;
    float v_avg;
    float v_target;
    float d_steer;
    float steer;
    float abs_out;
    float duty_peak;
    int8_t tdir;
    int8_t cdir;
    bool ok = false;
    bool sok = false;
    bool okl = false;
    bool okr = false;
    bool braking;
    uint32_t fault;

    if (!s_ready || fb == NULL || out == NULL)
        return false;
    if (!calc_is_finite(dt_s) || dt_s <= 0.0f)
        return false;
    if (!calc_is_finite(fb->v_left_mps) || !calc_is_finite(fb->v_right_mps) ||
        !calc_is_finite(fb->current_a) || !calc_is_finite(fb->imu_age_s) ||
        !calc_is_finite(fb->yaw_rate_rps) || !calc_is_finite(fb->roll_rad))
        return false;

    v_max = motion_calc_max_linear_mps(&s_motion_cfg);
    if (!(v_max > 0.0f))
        v_max = 1.0f;

    v_avg = 0.5f * (fb->v_left_mps + fb->v_right_mps);
    cdir = (fb->cur_dir != 0) ? (int8_t)calc_signf((float)fb->cur_dir)
                              : (int8_t)calc_signf(v_avg);

    /* 归一化指令 -> m/s */
    v_target = calc_clampf(s_target.speed_y, -1.0f, 1.0f) * v_max;
    tdir = (int8_t)calc_signf(s_target.speed_y);

    /* ABS 决策始终推进 (直通时输出被速度环替代) */
    abs_out = 0.0f;
#if OPEN_CALC_ABS
    abs_out = abs_brake_update(&s_abs, tdir, calc_absf(s_target.speed_y), cdir,
                               calc_absf(v_avg), dt_s, &ok);
    if (!ok)
        return false;
#else
    abs_out = calc_absf(s_target.speed_y);   /* ABS 关闭: 直通 */
    (void)ok;
#endif

    /* 稳定层: yaw/roll -> steer_trim, IMU 过期自动归零 */
    memset(&si, 0, sizeof(si));
    memset(&so, 0, sizeof(so));
    si.yaw_rate_rps = fb->yaw_rate_rps;
    si.roll_rad     = fb->roll_rad;
    si.speed_mps    = v_avg;
    si.dir          = cdir;
    si.imu_ok       = fb->imu_ok;
    si.imu_age_s    = fb->imu_age_s;
#if OPEN_CALC_STABILITY
    stability_calc_update(&s_stab, &si, dt_s, &so, &sok);
#else
    so.steer_trim = 0.0f;
    (void)sok;
#endif

    steer = speed_pi_apply_deadband(s_target.steering,
                                    s_pi_l.cfg.steer_deadband);
    steer = calc_clampf(steer + so.steer_trim, -1.0f, 1.0f);

    /* ABS 点刹时旁路 PI; ABS 直通时由 PI 接管 */
    braking = (s_abs.state == ABS_BRAKING) || (s_abs.state == ABS_TIMEOUT);
    if (braking)
    {
        tmp.duty_l = abs_out;
        tmp.duty_r = abs_out;
        speed_pi_reset(&s_pi_l);
        speed_pi_reset(&s_pi_r);
        tmp.speed_loop_active = false;
    }
    else
    {
        d_steer = steer * v_max * CMD_MIX_STEER_GAIN;
        tmp.duty_l = speed_pi_step(&s_pi_l,
                                   calc_clampf(v_target - d_steer, -v_max, v_max),
                                   fb->v_left_mps, dt_s, &okl);
        tmp.duty_r = speed_pi_step(&s_pi_r,
                                   calc_clampf(v_target + d_steer, -v_max, v_max),
                                   fb->v_right_mps, dt_s, &okr);
        if (!okl || !okr)
            return false;
        tmp.speed_loop_active = true;
    }

    /* 堵转: 电流由调用方注入, 0 电流不触发 */
    duty_peak = (calc_absf(tmp.duty_l) > calc_absf(tmp.duty_r))
                    ? calc_absf(tmp.duty_l)
                    : calc_absf(tmp.duty_r);
    fault = stall_guard_step(&s_stall, fb->current_a, calc_absf(v_avg),
                             duty_peak, dt_s, &sok);
    if ((fault & STAB_FAULT_STALL) != 0u)
    {
        tmp.duty_l = 0.0f;
        tmp.duty_r = 0.0f;
    }

    tmp.abs_state = s_abs.state;
    tmp.abs_ok    = true;
    tmp.steer_trim = so.steer_trim;
    tmp.faults = (fault & STAB_FAULT_STALL) ? CMD_MOTION_FAULT_STALL
                                            : CMD_MOTION_FAULT_NONE;
    *out = tmp;
    return true;
}

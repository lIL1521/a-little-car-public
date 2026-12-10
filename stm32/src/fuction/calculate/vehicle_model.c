/*
 * 平板车离线运动学模型 (纯 C)
 * - 前阿克曼转向 + 后二轮差速; 前转向失效时降级为纯差速
 * - 编码器计数输出可反算轮速, 供速度闭环
 * - 故障注入: 指令/反馈/总线/IMU/转向失联, 失效滑行到停
 * - 一阶速度响应仅用于闭环测试; speed_tau_s <= 0 时立即响应
 */
#include "calc/vehicle_model.h"
#include "calc/calc_guard.h"

#include <math.h>
#include <string.h>

static bool vehicle_config_ok(const VehicleModelConfig_t *c)
{
    return c != NULL &&
           calc_is_finite(c->wheelbase_m) && c->wheelbase_m > 0.0f &&
           calc_is_finite(c->track_m) && c->track_m > 0.0f &&
           calc_is_finite(c->max_steer_rad) &&
           c->max_steer_rad > 0.0f && c->max_steer_rad < 1.5f &&
           calc_is_finite(c->steer_rate_rad_s) && c->steer_rate_rad_s > 0.0f &&
           calc_is_finite(c->max_speed_mps) && c->max_speed_mps > 0.0f &&
           calc_is_finite(c->wheel_circumference_m) &&
           c->wheel_circumference_m > 0.0f &&
           calc_is_finite(c->gear_ratio) && c->gear_ratio > 0.0f &&
           calc_is_finite(c->encoder_cpr) && c->encoder_cpr > 0.0f &&
           calc_is_finite(c->speed_tau_s) && c->speed_tau_s >= 0.0f;
}

static float vehicle_wrap_pi(float a)
{
    while (a > VEHICLE_PI)
        a -= 2.0f * VEHICLE_PI;
    while (a < -VEHICLE_PI)
        a += 2.0f * VEHICLE_PI;
    return a;
}

static void vehicle_begin_frame(VehicleModelState_t *s)
{
    s->fault_flags = s->injected_faults;
}

static void vehicle_update_ackermann_geometry(VehicleModelState_t *s, float v)
{
    float half = s->cfg.track_m * 0.5f;
    float tan_s = tanf(s->steer_rad);
    float r_center;
    float r_in;
    float r_out;
    float sign;

    if (fabsf(tan_s) < VEHICLE_EPS)
    {
        s->steer_inner_rad = 0.0f;
        s->steer_outer_rad = 0.0f;
        s->v_front_inner_mps = v;
        s->v_front_outer_mps = v;
        return;
    }

    r_center = s->cfg.wheelbase_m / tan_s;
    sign = (r_center > 0.0f) ? 1.0f : -1.0f;

    if (r_center > 0.0f)
    {
        r_in  = r_center - half;
        r_out = r_center + half;
    }
    else
    {
        r_in  = -(r_center + half);
        r_out = -(r_center - half);
    }

    if (r_in <= VEHICLE_EPS)
    {
        r_in = VEHICLE_EPS;
    }

    s->steer_inner_rad = sign * atanf(s->cfg.wheelbase_m / r_in);
    s->steer_outer_rad = sign * atanf(s->cfg.wheelbase_m / r_out);
    s->v_front_inner_mps = fabsf(s->yaw_rate_rad_s) * hypotf(r_in, s->cfg.wheelbase_m);
    s->v_front_outer_mps = fabsf(s->yaw_rate_rad_s) * hypotf(r_out, s->cfg.wheelbase_m);
}

static bool vehicle_step_impl(VehicleModelState_t *s,
                              float duty_left,
                              float duty_right,
                              float steer_norm,
                              uint32_t dt_ms)
{
    bool failsafe;
    bool diff_mode;
    float dt;
    float v_target;
    float steer_target;
    float max_steer_step;
    float yaw_mid;

    if (s == NULL || !s->valid || dt_ms == 0)
        return false;

    if (!calc_is_finite(duty_left) || !calc_is_finite(duty_right) ||
        !calc_is_finite(steer_norm))
    {
        s->fault_flags |= VEHICLE_FAULT_CMD_INVALID;
        return false;
    }

    s->step_count++;

    failsafe = (s->fault_flags &
                (VEHICLE_FAULT_CMD_TIMEOUT |
                 VEHICLE_FAULT_LINK_LOST |
                 VEHICLE_FAULT_ENCODER_TIMEOUT)) != 0u;
    if (failsafe)
    {
        duty_left  = 0.0f;
        duty_right = 0.0f;
        steer_norm = 0.0f;
    }

    dt = (float)dt_ms * 0.001f;
    duty_left  = calc_clampf(duty_left, -1.0f, 1.0f);
    duty_right = calc_clampf(duty_right, -1.0f, 1.0f);
    steer_norm = calc_clampf(steer_norm, -1.0f, 1.0f);

    v_target = 0.5f * (duty_left + duty_right) * s->cfg.max_speed_mps;

    if (s->cfg.speed_tau_s > VEHICLE_EPS)
    {
        float a = dt / s->cfg.speed_tau_s;

        if (a > 1.0f)
            a = 1.0f;
        s->v_mps += (v_target - s->v_mps) * a;
    }
    else
    {
        s->v_mps = v_target;
    }

    steer_target = steer_norm * s->cfg.max_steer_rad;
    max_steer_step = s->cfg.steer_rate_rad_s * dt;
    s->steer_rad = calc_slewf(s->steer_rad, steer_target, max_steer_step);

    diff_mode = (s->fault_flags & VEHICLE_FAULT_STEER) != 0u;
    s->steer_mode = diff_mode ? VEHICLE_STEER_DIFFERENTIAL
                              : VEHICLE_STEER_ACKERMANN;

    if (diff_mode)
    {
        float vl_target = duty_left * s->cfg.max_speed_mps;
        float vr_target = duty_right * s->cfg.max_speed_mps;
        float v_diff = vr_target - vl_target;

        s->steer_rad = 0.0f;
        s->yaw_rate_rad_s = v_diff / s->cfg.track_m;
        s->steer_inner_rad = 0.0f;
        s->steer_outer_rad = 0.0f;
        s->v_front_inner_mps = s->v_mps;
        s->v_front_outer_mps = s->v_mps;
    }
    else
    {
        s->yaw_rate_rad_s = s->v_mps * tanf(s->steer_rad) / s->cfg.wheelbase_m;
        vehicle_update_ackermann_geometry(s, s->v_mps);
    }

    s->yaw_rate_rad_s = calc_clampf(s->yaw_rate_rad_s, -20.0f, 20.0f);

    /* 中点积分, 圆周闭合误差远小于 1% */
    yaw_mid = s->yaw_rad + 0.5f * s->yaw_rate_rad_s * dt;
    s->x_m += s->v_mps * cosf(yaw_mid) * dt;
    s->y_m += s->v_mps * sinf(yaw_mid) * dt;
    s->yaw_rad = vehicle_wrap_pi(s->yaw_rad + s->yaw_rate_rad_s * dt);

    s->v_left_mps  = s->v_mps - s->yaw_rate_rad_s * s->cfg.track_m * 0.5f;
    s->v_right_mps = s->v_mps + s->yaw_rate_rad_s * s->cfg.track_m * 0.5f;

    s->count_accum_left +=
        s->v_left_mps / s->cfg.wheel_circumference_m *
        s->cfg.gear_ratio * s->cfg.encoder_cpr * dt;
    s->count_accum_right +=
        s->v_right_mps / s->cfg.wheel_circumference_m *
        s->cfg.gear_ratio * s->cfg.encoder_cpr * dt;
    s->counts_left  = (int32_t)lroundf(s->count_accum_left);
    s->counts_right = (int32_t)lroundf(s->count_accum_right);

    return true;
}

void vehicle_model_init(VehicleModelState_t *s, const VehicleModelConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    s->steer_mode = VEHICLE_STEER_ACKERMANN;

    if (!vehicle_config_ok(cfg))
        return;

    s->cfg = *cfg;
    s->valid = true;
}

bool vehicle_model_step(VehicleModelState_t *s, const VehicleCmd_t *cmd,
                        uint32_t dt_ms)
{
    float duty_l;
    float duty_r;
    float steer_norm;
    float y;
    float x;

    if (s == NULL)
        return false;

    vehicle_begin_frame(s);

    if (!s->valid)
        return false;

    if (cmd == NULL)
    {
        s->fault_flags |= VEHICLE_FAULT_CMD_TIMEOUT;
        return vehicle_step_impl(s, 0.0f, 0.0f, 0.0f, dt_ms);
    }

    if (!calc_is_finite(cmd->y) || !calc_is_finite(cmd->x))
    {
        s->fault_flags |= VEHICLE_FAULT_CMD_INVALID;
        return false;
    }

    y = calc_clampf(cmd->y, -1.0f, 1.0f);
    x = calc_clampf(cmd->x, -1.0f, 1.0f);

    if (s->injected_faults & VEHICLE_FAULT_STEER)
    {
        duty_l = calc_clampf(y - x, -1.0f, 1.0f);
        duty_r = calc_clampf(y + x, -1.0f, 1.0f);
        steer_norm = 0.0f;
    }
    else
    {
        duty_l = y;
        duty_r = y;
        steer_norm = x;
    }

    return vehicle_step_impl(s, duty_l, duty_r, steer_norm, dt_ms);
}

bool vehicle_model_step_actuators(VehicleModelState_t *s,
                                  float duty_left,
                                  float duty_right,
                                  float steer_norm,
                                  uint32_t dt_ms)
{
    if (s == NULL)
        return false;

    vehicle_begin_frame(s);
    return vehicle_step_impl(s, duty_left, duty_right, steer_norm, dt_ms);
}

void vehicle_model_inject_faults(VehicleModelState_t *s, uint32_t fault_mask)
{
    if (s == NULL)
        return;

    s->injected_faults = fault_mask;
    s->fault_flags = fault_mask;
}

bool vehicle_model_speed_from_counts(const VehicleModelState_t *s,
                                     int32_t delta_left,
                                     int32_t delta_right,
                                     uint32_t dt_ms,
                                     float *v_left_mps,
                                     float *v_right_mps)
{
    float counts_per_s;
    float rpm_motor;
    float rpm_output;

    if (s == NULL || !s->valid || dt_ms == 0 ||
        v_left_mps == NULL || v_right_mps == NULL)
        return false;

    counts_per_s = (float)delta_left * 1000.0f / (float)dt_ms;
    rpm_motor = counts_per_s * 60.0f / s->cfg.encoder_cpr;
    rpm_output = rpm_motor / s->cfg.gear_ratio;
    *v_left_mps = rpm_output * s->cfg.wheel_circumference_m / 60.0f;

    counts_per_s = (float)delta_right * 1000.0f / (float)dt_ms;
    rpm_motor = counts_per_s * 60.0f / s->cfg.encoder_cpr;
    rpm_output = rpm_motor / s->cfg.gear_ratio;
    *v_right_mps = rpm_output * s->cfg.wheel_circumference_m / 60.0f;

    return calc_is_finite(*v_left_mps) && calc_is_finite(*v_right_mps);
}

float vehicle_rack_to_steer_rad(float rack_m, float pinion_pitch_diameter_m)
{
    if (!calc_is_finite(rack_m) || !calc_is_finite(pinion_pitch_diameter_m) ||
        pinion_pitch_diameter_m <= 0.0f)
        return 0.0f;

    /* s = r * δ, r = 节圆直径 / 2 */
    return rack_m / (pinion_pitch_diameter_m * 0.5f);
}

float vehicle_steer_to_rack_m(float steer_rad, float pinion_pitch_diameter_m)
{
    if (!calc_is_finite(steer_rad) || !calc_is_finite(pinion_pitch_diameter_m) ||
        pinion_pitch_diameter_m <= 0.0f)
        return 0.0f;

    return steer_rad * pinion_pitch_diameter_m * 0.5f;
}

/*
 * 离线车辆模型测试 (native, 无需硬件)
 * - 直线/圆环闭合、阿克曼内外轮、纯差速降级
 * - 编码器计数反算轮速、速度 PID 闭环
 * - 指令/反馈/总线/IMU/转向故障注入
 * - 电池 mAh 积分与自适应 dt 联合测试
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/vehicle_model.h"
#include "calc/battery_calc.h"
#include "calc/pid_calc.h"
}

static VehicleModelConfig_t base_cfg(void)
{
    VehicleModelConfig_t c;

    c.wheelbase_m           = 0.18f;
    c.track_m               = 0.14f;
    c.max_steer_rad         = 0.5f;
    c.steer_rate_rad_s      = 2.0f;
    c.max_speed_mps         = 1.0f;
    c.wheel_circumference_m = 0.204f;
    c.gear_ratio            = 18.8f;
    c.encoder_cpr           = 44.0f;
    c.speed_tau_s           = 0.0f;
    return c;
}

static void run_cmd(VehicleModelState_t *s, float y, float x,
                    uint32_t dt_ms, int n)
{
    VehicleCmd_t c;
    c.y = y;
    c.x = x;

    for (int i = 0; i < n; i++)
        TEST_ASSERT_TRUE(vehicle_model_step(s, &c, dt_ms));
}

static void presteer(VehicleModelState_t *s)
{
    /* y=0 原地打满转向: 2rad/s * 0.01s * 30 > 0.5rad */
    run_cmd(s, 0.0f, 1.0f, 10, 30);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, s->steer_rad);
}

void setUp(void) {}
void tearDown(void) {}

/* ── 参数与边界 ── */

static void test_invalid_config_rejected(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    VehicleCmd_t cmd = { 1.0f, 0.0f };

    c.wheelbase_m = 0.0f;
    vehicle_model_init(&s, &c);
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_FALSE(vehicle_model_step(&s, &cmd, 10));

    vehicle_model_init(&s, NULL);
    TEST_ASSERT_FALSE(s.valid);
}

static void test_nan_command_rejected(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    VehicleCmd_t cmd = { NAN, 0.0f };
    float x0;

    vehicle_model_init(&s, &c);
    x0 = s.x_m;

    TEST_ASSERT_FALSE(vehicle_model_step(&s, &cmd, 10));
    TEST_ASSERT_EQUAL_FLOAT(x0, s.x_m);
    TEST_ASSERT_TRUE((s.fault_flags & VEHICLE_FAULT_CMD_INVALID) != 0u);
}

/* ── 运动学 ── */

static void test_straight_line_and_counts(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    float expected_counts = 1.0f / c.wheel_circumference_m *
                            c.gear_ratio * c.encoder_cpr;

    vehicle_model_init(&s, &c);
    run_cmd(&s, 1.0f, 0.0f, 10, 100);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, s.x_m);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.y_m);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.yaw_rad);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, s.v_mps);
    TEST_ASSERT_EQUAL_INT32(s.counts_left, s.counts_right);
    TEST_ASSERT_INT32_WITHIN(2, (int32_t)expected_counts, s.counts_left);
}

static void test_left_turn_direction(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;

    vehicle_model_init(&s, &c);
    presteer(&s);
    run_cmd(&s, 0.5f, 1.0f, 10, 10);

    TEST_ASSERT_TRUE(s.yaw_rad > 0.0f);
    TEST_ASSERT_TRUE(s.y_m > 0.0f);
    TEST_ASSERT_TRUE(s.v_left_mps < s.v_right_mps);
    TEST_ASSERT_TRUE(s.steer_inner_rad > s.steer_outer_rad);
}

static void test_circle_closes(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    float radius = c.wheelbase_m / tanf(c.max_steer_rad);
    int steps = (int)lroundf(2.0f * VEHICLE_PI * radius / 0.5f / 0.01f);

    vehicle_model_init(&s, &c);
    presteer(&s);
    run_cmd(&s, 0.5f, 1.0f, 10, steps);

    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, hypotf(s.x_m, s.y_m));
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, fabsf(s.yaw_rad));
}

static void test_steer_rate_limit(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    VehicleCmd_t cmd = { 0.0f, 1.0f };

    vehicle_model_init(&s, &c);
    TEST_ASSERT_TRUE(vehicle_model_step(&s, &cmd, 10));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.02f, s.steer_rad); /* 2rad/s * 10ms */

    run_cmd(&s, 0.0f, 1.0f, 10, 30);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.5f, s.steer_rad);
}

static void test_ackermann_inner_outer(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    float cot_diff;

    vehicle_model_init(&s, &c);
    presteer(&s);

    /* cot(δ_out) - cot(δ_in) = W/L (左转, 内轮角度更大) */
    cot_diff = 1.0f / tanf(s.steer_outer_rad) -
               1.0f / tanf(s.steer_inner_rad);

    TEST_ASSERT_TRUE(s.steer_inner_rad > s.steer_outer_rad);
    TEST_ASSERT_FLOAT_WITHIN(2e-3f, c.track_m / c.wheelbase_m, cot_diff);
}

static void test_reverse_turn_sign(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;

    vehicle_model_init(&s, &c);
    presteer(&s);
    run_cmd(&s, -1.0f, 1.0f, 10, 50);

    TEST_ASSERT_TRUE(s.yaw_rad < 0.0f);
    TEST_ASSERT_TRUE(s.x_m < 0.0f);
}

static void test_command_clamped(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;

    vehicle_model_init(&s, &c);
    run_cmd(&s, 5.0f, 5.0f, 10, 30);

    TEST_ASSERT_FLOAT_WITHIN(1e-4f, c.max_speed_mps, s.v_mps);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, c.max_steer_rad, s.steer_rad);
}

static void test_yaw_wrapped(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    float radius = c.wheelbase_m / tanf(c.max_steer_rad);
    int steps = (int)lroundf(2.0f * VEHICLE_PI * radius / 0.5f / 0.01f);

    vehicle_model_init(&s, &c);
    presteer(&s);
    run_cmd(&s, 0.5f, 1.0f, 10, steps * 3);

    TEST_ASSERT_TRUE(s.yaw_rad >= -VEHICLE_PI);
    TEST_ASSERT_TRUE(s.yaw_rad <=  VEHICLE_PI);
}

/* ── 降级与故障注入 ── */

static void test_differential_fallback(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    VehicleCmd_t cmd = { 1.0f, 1.0f };

    vehicle_model_init(&s, &c);
    vehicle_model_inject_faults(&s, VEHICLE_FAULT_STEER);
    TEST_ASSERT_TRUE(vehicle_model_step(&s, &cmd, 10));

    TEST_ASSERT_EQUAL(VEHICLE_STEER_DIFFERENTIAL, s.steer_mode);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, s.steer_rad);
    TEST_ASSERT_TRUE(s.yaw_rate_rad_s > 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, s.v_left_mps);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, s.v_right_mps);
}

static void test_cmd_timeout_failsafe(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;

    c.speed_tau_s = 0.1f;
    vehicle_model_init(&s, &c);
    run_cmd(&s, 1.0f, 0.0f, 10, 100);

    vehicle_model_inject_faults(&s, VEHICLE_FAULT_CMD_TIMEOUT);
    for (int i = 0; i < 100; i++)
        TEST_ASSERT_TRUE(vehicle_model_step(&s, NULL, 10));

    TEST_ASSERT_TRUE(s.v_mps < 0.01f);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, s.steer_rad);
    TEST_ASSERT_TRUE((s.fault_flags & VEHICLE_FAULT_CMD_TIMEOUT) != 0u);
}

static void test_link_and_encoder_timeout_failsafe(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    VehicleCmd_t cmd = { 1.0f, 0.0f };

    vehicle_model_init(&s, &c);

    vehicle_model_inject_faults(&s, VEHICLE_FAULT_LINK_LOST);
    TEST_ASSERT_TRUE(vehicle_model_step(&s, &cmd, 10));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, s.v_mps);
    TEST_ASSERT_TRUE((s.fault_flags & VEHICLE_FAULT_LINK_LOST) != 0u);

    vehicle_model_inject_faults(&s, VEHICLE_FAULT_ENCODER_TIMEOUT);
    TEST_ASSERT_TRUE(vehicle_model_step(&s, &cmd, 10));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, s.v_mps);
    TEST_ASSERT_TRUE((s.fault_flags & VEHICLE_FAULT_ENCODER_TIMEOUT) != 0u);
}

static void test_imu_invalid_keeps_kinematics(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    VehicleCmd_t cmd = { 1.0f, 0.0f };

    vehicle_model_init(&s, &c);
    vehicle_model_inject_faults(&s, VEHICLE_FAULT_IMU_INVALID);
    TEST_ASSERT_TRUE(vehicle_model_step(&s, &cmd, 100));

    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.1f, s.x_m);
    TEST_ASSERT_TRUE((s.fault_flags & VEHICLE_FAULT_IMU_INVALID) != 0u);
}

static void test_encoder_anomaly_flags(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    VehicleCmd_t cmd = { 1.0f, 0.0f };

    vehicle_model_init(&s, &c);

    vehicle_model_inject_faults(&s, VEHICLE_FAULT_ENCODER_STUCK);
    vehicle_model_step(&s, &cmd, 10);
    TEST_ASSERT_TRUE((s.fault_flags & VEHICLE_FAULT_ENCODER_STUCK) != 0u);

    vehicle_model_inject_faults(&s, VEHICLE_FAULT_ENCODER_SPIKE);
    vehicle_model_step(&s, &cmd, 10);
    TEST_ASSERT_TRUE((s.fault_flags & VEHICLE_FAULT_ENCODER_SPIKE) != 0u);
}

/* ── 轮速反馈与闭环 ── */

static void test_speed_from_counts(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    float vl = 0.0f;
    float vr = 0.0f;

    vehicle_model_init(&s, &c);
    TEST_ASSERT_TRUE(vehicle_model_step_actuators(&s, 0.5f, 0.5f, 0.0f, 100));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, s.v_mps);

    TEST_ASSERT_TRUE(vehicle_model_speed_from_counts(
        &s, s.counts_left, s.counts_right, 100, &vl, &vr));

    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, vl);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, vr);
}

static void test_closed_loop_speed_pid(void)
{
    VehicleModelConfig_t c = base_cfg();
    VehicleModelState_t s;
    PidCalcConfig_t pc;
    PidCalcState_t pid;
    float duty = 0.0f;

    c.speed_tau_s = 0.12f;

    pc.kp = 1.5f;
    pc.ki = 3.0f;
    pc.kd = 0.0f;
    pc.out_min = -1.0f;
    pc.out_max = 1.0f;
    pc.integral_limit = 0.8f;
    pc.deriv_lpf_alpha = 0.0f;

    vehicle_model_init(&s, &c);
    pid_calc_init(&pid, &pc);

    for (int i = 0; i < 150; i++)
    {
        int32_t l0 = s.counts_left;
        int32_t r0 = s.counts_right;
        float vl;
        float vr;
        float meas;
        bool ok = false;

        TEST_ASSERT_TRUE(vehicle_model_step_actuators(&s, duty, duty, 0.0f, 20));
        TEST_ASSERT_TRUE(vehicle_model_speed_from_counts(
            &s, s.counts_left - l0, s.counts_right - r0, 20, &vl, &vr));

        meas = 0.5f * (vl + vr);
        duty = pid_calc_step(&pid, 0.5f, meas, 0.02f, &ok);

        TEST_ASSERT_TRUE(ok);
        TEST_ASSERT_TRUE(duty >= -1.0f && duty <= 1.0f);
    }

    TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.5f, s.v_mps);
}

/* ── 电池 mAh + 自适应控制周期 ── */

static void test_battery_scheduler_variable_dt(void)
{
    BatteryCalcConfig_t bc;
    BatteryCalcState_t bs;
    VehicleModelConfig_t vc = base_cfg();
    VehicleModelState_t vs;
    float currents[3] = { 2.0f, 2.0f, 0.5f };
    float voltages[3] = { 11.1f, 11.1f, 11.1f };
    float elapsed_s = 0.0f;
    float distance_m = 0.0f;
    uint32_t dt_ms = 1000;
    int guard = 0;

    battery_calc_default_config(&bc);
    battery_calc_init(&bs, &bc, 3, 0.0f);
    vehicle_model_init(&vs, &vc);

    while (elapsed_s < 30.0f && guard++ < 1000)
    {
        float x0 = vs.x_m;

        TEST_ASSERT_EQUAL(BATTERY_SAMPLE_OK,
                          battery_calc_update(&bs, voltages, currents, 3, dt_ms));
        TEST_ASSERT_TRUE(vehicle_model_step_actuators(&vs, 0.5f, 0.5f, 0.0f, dt_ms));

        distance_m += fabsf(vs.x_m - x0);
        elapsed_s += (float)dt_ms * 0.001f;

        dt_ms = battery_calc_next_interval_ms(&bs);
        TEST_ASSERT_TRUE(dt_ms >= bc.interval_min_ms);
        TEST_ASSERT_TRUE(dt_ms <= bc.interval_max_ms);
    }

    /* 最后一步可能越过 30s, 以实际 elapsed 为基准 */
    TEST_ASSERT_TRUE(elapsed_s >= 30.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 4.5f * elapsed_s / 3.6f, bs.used_mah);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.5f * elapsed_s, distance_m);
    TEST_ASSERT_TRUE(bs.soc_pct < 100.0f);
}

/* ── 齿条/转角映射 ── */

static void test_rack_pinion_roundtrip(void)
{
    float rack = vehicle_steer_to_rack_m(0.5f, 0.02f);

    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.005f, rack);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f,
                             vehicle_rack_to_steer_rad(rack, 0.02f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f,
                             vehicle_rack_to_steer_rad(0.01f, 0.0f));
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();

    RUN_TEST(test_invalid_config_rejected);
    RUN_TEST(test_nan_command_rejected);

    RUN_TEST(test_straight_line_and_counts);
    RUN_TEST(test_left_turn_direction);
    RUN_TEST(test_circle_closes);
    RUN_TEST(test_steer_rate_limit);
    RUN_TEST(test_ackermann_inner_outer);
    RUN_TEST(test_reverse_turn_sign);
    RUN_TEST(test_command_clamped);
    RUN_TEST(test_yaw_wrapped);

    RUN_TEST(test_differential_fallback);
    RUN_TEST(test_cmd_timeout_failsafe);
    RUN_TEST(test_link_and_encoder_timeout_failsafe);
    RUN_TEST(test_imu_invalid_keeps_kinematics);
    RUN_TEST(test_encoder_anomaly_flags);

    RUN_TEST(test_speed_from_counts);
    RUN_TEST(test_closed_loop_speed_pid);
    RUN_TEST(test_battery_scheduler_variable_dt);

    RUN_TEST(test_rack_pinion_roundtrip);

    return UNITY_END();
}

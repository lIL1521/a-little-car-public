/*
 * 车辆控制系统测试
 * 覆盖: 轮速卡尔曼、增量式 PI(限幅/静摩擦/死区)、稳定律与 IMU 门控、
 *       堵转保护、控制层 ABS 旁路 / PI 接管 / 堵转归零
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/wheel_speed_calc.h"
#include "calc/speed_pi_calc.h"
#include "calc/stability_calc.h"
#include "cmd_motion_control.h"
}

void setUp(void) {}
void tearDown(void) {}

static void wheel_cfg(WheelSpeedConfig_t *c)
{
    c->encoder_cpr = 44.0f;
    c->gear_ratio = 18.8f;
    c->wheel_circumference_m = 0.204f;
    c->max_speed_mps = 1.5f;
    c->kf_q = 1e-4f;
    c->kf_r = 1e-2f;
}

/* 10 计数 / 10ms ≈ 0.2466 m/s */
static void test_wheel_speed_raw(void)
{
    WheelSpeedState_t s;
    WheelSpeedConfig_t c;
    float v = -1.0f;

    wheel_cfg(&c);
    wheel_speed_init(&s, &c);

    TEST_ASSERT_TRUE(wheel_speed_update(&s, 10, 0.01f, &v));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.2466f, v);
}

/* 卡尔曼: 尖峰被限幅, 后续零计数时平滑衰减而非瞬时归零 */
static void test_wheel_speed_kalman_smooths(void)
{
    WheelSpeedState_t s;
    WheelSpeedConfig_t c;
    float v = 0.0f;

    wheel_cfg(&c);
    wheel_speed_init(&s, &c);

    TEST_ASSERT_TRUE(wheel_speed_update(&s, 10000, 0.01f, &v));
    TEST_ASSERT_TRUE(v <= 1.5f);

    TEST_ASSERT_TRUE(wheel_speed_update(&s, 0, 0.01f, &v));
    TEST_ASSERT_TRUE(v > 0.0f);
    TEST_ASSERT_TRUE(v < 1.5f);
}

/* 非法 dt: 不推进 */
static void test_wheel_speed_invalid_dt(void)
{
    WheelSpeedState_t s;
    WheelSpeedConfig_t c;
    float v = -1.0f;

    wheel_cfg(&c);
    wheel_speed_init(&s, &c);

    TEST_ASSERT_FALSE(wheel_speed_update(&s, 10, 0.0f, &v));
    TEST_ASSERT_FALSE(s.valid);
}

/* 纯 P: 1*0.8 + 静摩擦 0.12 = 0.92 */
static void test_speed_pi_proportional(void)
{
    SpeedPiState_t s;
    SpeedPiConfig_t c;

    c.kp = 0.8f;
    c.ki = 0.0f;
    c.out_min = -1.0f;
    c.out_max = 1.0f;
    c.static_friction = 0.12f;
    c.steer_deadband = 0.05f;
    speed_pi_init(&s, &c);

    bool ok = false;
    float d = speed_pi_step(&s, 1.0f, 0.0f, 0.01f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.92f, d);
}

/* 输出限幅 + 抗饱和: 持续误差不越界 */
static void test_speed_pi_saturates(void)
{
    SpeedPiState_t s;
    SpeedPiConfig_t c;
    bool ok = false;
    float d = 0.0f;

    c.kp = 5.0f;
    c.ki = 2.0f;
    c.out_min = -1.0f;
    c.out_max = 1.0f;
    c.static_friction = 0.0f;
    c.steer_deadband = 0.05f;
    speed_pi_init(&s, &c);

    for (int i = 0; i < 200; i++)
        d = speed_pi_step(&s, 10.0f, 0.0f, 0.01f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.0f, d);
}

/* 转向死区: 小于阈值归零 */
static void test_steer_deadband(void)
{
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, speed_pi_apply_deadband(0.01f, 0.05f));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, speed_pi_apply_deadband(-0.049f, 0.05f));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.1f, speed_pi_apply_deadband(0.1f, 0.05f));
}

/* 稳定律: 新鲜 IMU 输出插值后的 trim */
static void test_stability_fresh_trim(void)
{
    StabilityCtx_t s;
    StabilityInput_t in;
    StabilityOutput_t out;
    bool ok = false;

    stability_calc_init(&s, NULL);
    in.yaw_rate_rps = 2.0f;
    in.roll_rad = 0.0f;
    in.pitch_rad = 0.0f;
    in.speed_mps = 0.3f;
    in.dir = 1;
    in.imu_ok = true;
    in.imu_age_s = 0.1f;

    stability_calc_update(&s, &in, 0.01f, &out, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_TRUE(out.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.03f, out.steer_trim); /* 0.7*0 + 0.3*0.1 */
}

/* IMU 过期 / imu_ok=false: trim 立即归零 */
static void test_stability_gating(void)
{
    StabilityCtx_t s;
    StabilityInput_t in;
    StabilityOutput_t out;
    bool ok = false;

    stability_calc_init(&s, NULL);
    in.yaw_rate_rps = 2.0f;
    in.roll_rad = 0.1f;
    in.pitch_rad = 0.0f;
    in.speed_mps = 0.3f;
    in.dir = 1;
    in.imu_ok = true;
    in.imu_age_s = 0.1f;
    stability_calc_update(&s, &in, 0.01f, &out, &ok);
    TEST_ASSERT_TRUE(out.steer_trim > 0.0f);

    in.imu_age_s = 5.0f;
    stability_calc_update(&s, &in, 0.01f, &out, &ok);
    TEST_ASSERT_FALSE(out.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out.steer_trim);

    in.imu_age_s = 0.1f;
    in.imu_ok = false;
    stability_calc_update(&s, &in, 0.01f, &out, &ok);
    TEST_ASSERT_FALSE(out.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out.steer_trim);
}

/* 堵转: 持续超阈 0.5s 置 FAULT, 电流恢复后清除 */
static void test_stall_guard(void)
{
    StallGuardState_t s;
    uint32_t fault = 0;
    bool ok = false;

    stall_guard_init(&s, NULL);

    for (int i = 0; i < 6; i++)
        fault = stall_guard_step(&s, 3.0f, 0.0f, 0.5f, 0.1f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_UINT32(STAB_FAULT_STALL, fault);
    TEST_ASSERT_TRUE(s.stalled);

    fault = stall_guard_step(&s, 0.0f, 0.0f, 0.5f, 0.1f, &ok);
    TEST_ASSERT_EQUAL_UINT32(STAB_FAULT_NONE, fault);
    TEST_ASSERT_FALSE(s.stalled);
}

/* 堵转: 占空低于 duty_min 不判定 (静止待机) */
static void test_stall_guard_low_duty(void)
{
    StallGuardState_t s;
    bool ok = false;

    stall_guard_init(&s, NULL);
    for (int i = 0; i < 10; i++)
        (void)stall_guard_step(&s, 3.0f, 0.0f, 0.1f, 0.1f, &ok);

    TEST_ASSERT_EQUAL_UINT32(STAB_FAULT_NONE, s.fault);
}

/* 控制层: 有轮速无反向 -> PI 接管 */
static void test_cmd_pi_takes_over(void)
{
    CmdMotionInput_t in = {0.0f, 0.0f, 0.5f, 0.0f};
    CmdMotionFeedback_t fb;
    CmdMotionOut_t out;

    cmd_motion_control_init();
    cmd_motion_control_submit(&in);

    fb.v_left_mps = 0.0f;
    fb.v_right_mps = 0.0f;
    fb.cur_dir = 0;
    fb.current_a = 0.0f;
    fb.yaw_rate_rps = 0.0f;
    fb.roll_rad = 0.0f;
    fb.imu_ok = false;
    fb.imu_age_s = -1.0f;

    TEST_ASSERT_TRUE(cmd_motion_control_update_fb(&fb, 0.01f, &out));
    TEST_ASSERT_TRUE(out.speed_loop_active);
    TEST_ASSERT_TRUE(out.duty_l > 0.5f);
    TEST_ASSERT_TRUE(out.duty_r > 0.5f);
}

/* 控制层: 指令与轮速反向 -> ABS 旁路 PI */
static void test_cmd_abs_bypass(void)
{
    CmdMotionInput_t in = {0.0f, 0.0f, -0.5f, 0.0f};
    CmdMotionFeedback_t fb;
    CmdMotionOut_t out;

    cmd_motion_control_init();
    cmd_motion_control_submit(&in);

    fb.v_left_mps = 0.5f;
    fb.v_right_mps = 0.5f;
    fb.cur_dir = 1;
    fb.current_a = 0.0f;
    fb.yaw_rate_rps = 0.0f;
    fb.roll_rad = 0.0f;
    fb.imu_ok = false;
    fb.imu_age_s = -1.0f;

    TEST_ASSERT_TRUE(cmd_motion_control_update_fb(&fb, 0.01f, &out));
    TEST_ASSERT_FALSE(out.speed_loop_active);
    TEST_ASSERT_EQUAL_INT(ABS_BRAKING, out.abs_state);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, out.duty_l, out.duty_r);
}

/* 控制层: 堵转持续 -> fault 且输出归零 */
static void test_cmd_stall_fault(void)
{
    CmdMotionInput_t in = {0.0f, 0.0f, 0.5f, 0.0f};
    CmdMotionFeedback_t fb;
    CmdMotionOut_t out;

    cmd_motion_control_init();
    cmd_motion_control_submit(&in);

    fb.v_left_mps = 0.0f;
    fb.v_right_mps = 0.0f;
    fb.cur_dir = 0;
    fb.current_a = 3.0f;
    fb.yaw_rate_rps = 0.0f;
    fb.roll_rad = 0.0f;
    fb.imu_ok = false;
    fb.imu_age_s = -1.0f;

    for (int i = 0; i < 60; i++)
        TEST_ASSERT_TRUE(cmd_motion_control_update_fb(&fb, 0.01f, &out));

    TEST_ASSERT_TRUE((out.faults & CMD_MOTION_FAULT_STALL) != 0u);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out.duty_l);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out.duty_r);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_wheel_speed_raw);
    RUN_TEST(test_wheel_speed_kalman_smooths);
    RUN_TEST(test_wheel_speed_invalid_dt);
    RUN_TEST(test_speed_pi_proportional);
    RUN_TEST(test_speed_pi_saturates);
    RUN_TEST(test_steer_deadband);
    RUN_TEST(test_stability_fresh_trim);
    RUN_TEST(test_stability_gating);
    RUN_TEST(test_stall_guard);
    RUN_TEST(test_stall_guard_low_duty);
    RUN_TEST(test_cmd_pi_takes_over);
    RUN_TEST(test_cmd_abs_bypass);
    RUN_TEST(test_cmd_stall_fault);
    return UNITY_END();
}

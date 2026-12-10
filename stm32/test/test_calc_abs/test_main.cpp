/*
 * ABS 点刹 + 车身稳定占位 测试
 * 覆盖: 直通、反向触发点刹、点刹通断、低速断开、零指令刹停/保持、
 *       反向指令 1s 确认终止、确认不足不终止、超时撤力、非法 dt、稳定恒 0
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/abs_brake.h"
#include "calc/stability_calc.h"
}

void setUp(void) {}
void tearDown(void) {}

static AbsBrakeCtx_t make_ctx(void)
{
    AbsBrakeCtx_t s;

    abs_brake_init(&s, NULL);
    return s;
}

/* 正常同向指令: 直通 */
static void test_passthrough(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;

    float d = abs_brake_update(&s, 1, 0.5f, 1, 0.5f, 0.01f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_IDLE, s.state);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.5f, d);
}

/* 指令与当前转向相反: 进入点刹, 制动方向与当前转向相反 */
static void test_reverse_starts_braking(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;

    float d = abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.01f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_BRAKING, s.state);
    TEST_ASSERT_EQUAL_INT(1, s.brake_dir);
    TEST_ASSERT_TRUE(d >= 0.0f);
}

/* 点刹必须是"间断"的: 一段周期内既有输出也有断开 */
static void test_pulse_alternates(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;
    int on = 0;
    int off = 0;

    for (int i = 0; i < 250; i++) /* 2.5s < timeout 3s */
    {
        float d = abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.01f, &ok);
        if (d > 0.01f)
            on++;
        else if (fabsf(d) < 0.000001f)
            off++;
    }

    TEST_ASSERT_EQUAL_INT(ABS_BRAKING, s.state);
    TEST_ASSERT_TRUE(on > 0);
    TEST_ASSERT_TRUE(off > 0);
}

/* 低速 (<0.1m/s) 断开刹车; 零指令 -> 保持输出 0 */
static void test_low_speed_ends_to_hold(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;

    (void)abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.01f, &ok);
    float d = abs_brake_update(&s, 0, 0.0f, -1, 0.05f, 0.01f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_HOLD, s.state);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, d);
}

/* 静止 + 零指令: 直接保持, 不再点刹 */
static void test_zero_cmd_at_rest(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;

    float d = abs_brake_update(&s, 0, 0.0f, 0, 0.0f, 0.01f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_HOLD, s.state);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, d);
}

/* 零指令但仍在动: 默认刹车, 制动方向与运动方向相反 */
static void test_zero_cmd_brakes_while_moving(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;

    float d = abs_brake_update(&s, 0, 0.0f, 1, 0.6f, 0.01f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_BRAKING, s.state);
    TEST_ASSERT_EQUAL_INT(-1, s.brake_dir);
    TEST_ASSERT_TRUE(d <= 0.0f);
}

/* 刹车后指令翻回原方向并持续 >=1s: 终止刹车, 直通新指令 */
static void test_abort_after_confirm(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;
    float d = 0.0f;

    (void)abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.01f, &ok);
    for (int i = 0; i < 10; i++) /* 10 x 0.1s = 1.0s */
        d = abs_brake_update(&s, -1, 0.4f, -1, 0.8f, 0.1f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_IDLE, s.state);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, -0.4f, d);
}

/* 确认时长不足 (<1s) 即撤销: 不终止刹车 (防抖) */
static void test_abort_requires_full_confirm(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;

    (void)abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.01f, &ok);
    for (int i = 0; i < 5; i++) /* 0.5s */
        (void)abs_brake_update(&s, -1, 0.4f, -1, 0.8f, 0.1f, &ok);
    (void)abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.1f, &ok);

    TEST_ASSERT_EQUAL_INT(ABS_BRAKING, s.state);
}

/* 一直刹不住: 超时撤力; 目标不再要求反向时解除 */
static void test_timeout_then_clear(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = false;
    float d = 0.0f;

    for (int i = 0; i < 40; i++) /* 4.0s > timeout 3.0s (留浮点累加余量) */
        d = abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.1f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_TIMEOUT, s.state);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, d);

    d = abs_brake_update(&s, -1, 0.4f, -1, 0.8f, 0.1f, &ok);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_INT(ABS_IDLE, s.state);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, -0.4f, d);
}

/* 非法 dt: 不推进状态, ok=false */
static void test_invalid_dt(void)
{
    AbsBrakeCtx_t s = make_ctx();
    bool ok = true;

    float d = abs_brake_update(&s, 1, 0.5f, -1, 0.8f, 0.0f, &ok);

    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, d);
    TEST_ASSERT_EQUAL_INT(ABS_IDLE, s.state);
}

/* 车身稳定: IMU 无效/龄期未知时门控归零, 输出中性 */
static void test_stability_neutral(void)
{
    StabilityCtx_t s;
    StabilityInput_t in;
    StabilityOutput_t out;
    bool ok = false;

    stability_calc_init(&s, NULL);
    in.yaw_rate_rps = 0.5f;
    in.roll_rad = 0.1f;
    in.pitch_rad = 0.02f;
    in.speed_mps = 0.3f;
    in.dir = 1;
    in.imu_ok = false;
    in.imu_age_s = -1.0f;

    stability_calc_update(&s, &in, 0.01f, &out, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, out.steer_trim);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, out.duty_trim_l);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, out.duty_trim_r);
    TEST_ASSERT_FALSE(out.valid);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_passthrough);
    RUN_TEST(test_reverse_starts_braking);
    RUN_TEST(test_pulse_alternates);
    RUN_TEST(test_low_speed_ends_to_hold);
    RUN_TEST(test_zero_cmd_at_rest);
    RUN_TEST(test_zero_cmd_brakes_while_moving);
    RUN_TEST(test_abort_after_confirm);
    RUN_TEST(test_abort_requires_full_confirm);
    RUN_TEST(test_timeout_then_clear);
    RUN_TEST(test_invalid_dt);
    RUN_TEST(test_stability_neutral);
    return UNITY_END();
}

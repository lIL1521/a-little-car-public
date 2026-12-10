/*
 * 运动学计算测试
 * 覆盖: 计数→rpm→线速度、方向、dt=0、计数跳变、配置非法、
 *       前馈占空比、齿条节圆周长、差速/转向混控、NaN。
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/motion_calc.h"
}

static MotionCalcConfig_t make_cfg(void)
{
    MotionCalcConfig_t c;

    c.gear_ratio             = 18.8f;
    c.encoder_cpr            = 44.0f;
    c.output_circumference_m = 0.1f;
    c.no_load_output_rpm     = 530.0f;
    c.max_count_rate         = 100000.0f;
    return c;
}

static void test_counts_to_rpm_and_speed(void)
{
    MotionCalcState_t s;
    MotionCalcConfig_t c = make_cfg();

    motion_calc_init(&s, &c);
    TEST_ASSERT_TRUE(s.config_valid);

    /* 44 counts/s = 60 motor rpm; 60/18.8 output rpm */
    TEST_ASSERT_TRUE(motion_calc_update(&s, 44, 1000));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 60.0f, s.rpm_motor);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 60.0f / 18.8f, s.rpm_output);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, (60.0f / 18.8f) * 0.1f / 60.0f, s.linear_mps);
    TEST_ASSERT_EQUAL_INT8(1, s.direction);
    TEST_ASSERT_TRUE(s.duty > 0.0f && s.duty < 1.0f);
}

static void test_linear_speed_direct(void)
{
    MotionCalcState_t s;
    MotionCalcConfig_t c;

    c.gear_ratio             = 1.0f;
    c.encoder_cpr            = 60.0f;
    c.output_circumference_m = 0.1f;
    c.no_load_output_rpm     = 381.0f;
    c.max_count_rate         = 100000.0f;

    motion_calc_init(&s, &c);

    TEST_ASSERT_TRUE(motion_calc_update(&s, 60, 1000));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 60.0f, s.rpm_output);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.1f, s.linear_mps);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.15748f, s.duty);
}

static void test_negative_direction(void)
{
    MotionCalcState_t s;
    MotionCalcConfig_t c = make_cfg();

    motion_calc_init(&s, &c);

    TEST_ASSERT_TRUE(motion_calc_update(&s, -44, 1000));
    TEST_ASSERT_EQUAL_INT8(-1, s.direction);
    TEST_ASSERT_TRUE(s.linear_mps < 0.0f);
    TEST_ASSERT_TRUE(s.duty < 0.0f);
}

static void test_dt_zero_rejected(void)
{
    MotionCalcState_t s;
    MotionCalcConfig_t c = make_cfg();

    motion_calc_init(&s, &c);

    TEST_ASSERT_FALSE(motion_calc_update(&s, 44, 0));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(1, s.reject_count);
}

static void test_count_jump_rejected(void)
{
    MotionCalcState_t s;
    MotionCalcConfig_t c = make_cfg();

    c.max_count_rate = 1000.0f;
    motion_calc_init(&s, &c);

    TEST_ASSERT_FALSE(motion_calc_update(&s, 10000, 1000));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(1, s.reject_count);
}

static void test_invalid_config(void)
{
    MotionCalcState_t s;
    MotionCalcConfig_t c = make_cfg();

    c.gear_ratio = 0.0f;
    motion_calc_init(&s, &c);

    TEST_ASSERT_FALSE(s.config_valid);
    TEST_ASSERT_FALSE(motion_calc_update(&s, 1, 1000));
}

static void test_duty_from_linear(void)
{
    MotionCalcConfig_t c = make_cfg();

    /* max = 530 * 0.1 / 60 = 0.8833 m/s */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.88333f, motion_calc_max_linear_mps(&c));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, motion_calc_duty_from_linear(&c, 0.441667f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, motion_calc_duty_from_linear(&c, 2.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.0f, motion_calc_duty_from_linear(&c, -2.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, motion_calc_duty_from_linear(&c, NAN));
}

static void test_pitch_circumference(void)
{
    /* m=0.5mm, z=20 -> pi*0.5*20/1000 = 0.0314159m */
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.03141593f,
                             motion_pitch_circumference(0.5f, 20));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f,
                             motion_pitch_circumference(0.0f, 20));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f,
                             motion_pitch_circumference(0.5f, 0));
}

static void test_differential_mix(void)
{
    float l, r;

    TEST_ASSERT_TRUE(motion_mix_differential(1.0f, 1.0f, &l, &r));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, l);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, r);

    TEST_ASSERT_TRUE(motion_mix_differential(1.0f, -1.0f, &l, &r));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, l);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, r);

    TEST_ASSERT_TRUE(motion_mix_differential(0.5f, 0.25f, &l, &r));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.25f, l);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.75f, r);

    /* 饱和 */
    TEST_ASSERT_TRUE(motion_mix_differential(1.0f, 2.0f, &l, &r));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.0f, l);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, r);
}

static void test_steer_mix(void)
{
    float drive, steer;

    TEST_ASSERT_TRUE(motion_mix_steer(0.8f, -0.3f, &drive, &steer));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.8f, drive);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -0.3f, steer);

    TEST_ASSERT_TRUE(motion_mix_steer(2.0f, -2.0f, &drive, &steer));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, drive);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.0f, steer);
}

static void test_mix_nan_and_null(void)
{
    float a = 7.0f, b = 7.0f;

    TEST_ASSERT_FALSE(motion_mix_differential(NAN, 0.0f, &a, &b));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, a);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, b);

    TEST_ASSERT_FALSE(motion_mix_differential(0.0f, INFINITY, &a, &b));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, a);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, b);

    TEST_ASSERT_FALSE(motion_mix_differential(0.0f, 0.0f, NULL, &b));
    TEST_ASSERT_FALSE(motion_mix_steer(0.0f, 0.0f, &a, NULL));
}

void setUp(void)
{
}

void tearDown(void)
{
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_counts_to_rpm_and_speed);
    RUN_TEST(test_linear_speed_direct);
    RUN_TEST(test_negative_direction);
    RUN_TEST(test_dt_zero_rejected);
    RUN_TEST(test_count_jump_rejected);
    RUN_TEST(test_invalid_config);
    RUN_TEST(test_duty_from_linear);
    RUN_TEST(test_pitch_circumference);
    RUN_TEST(test_differential_mix);
    RUN_TEST(test_steer_mix);
    RUN_TEST(test_mix_nan_and_null);
    return UNITY_END();
}

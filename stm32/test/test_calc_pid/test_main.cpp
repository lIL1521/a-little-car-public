/*
 * PID 计算测试
 * 覆盖: P/I/D、微分先行、输出限幅、条件积分抗饱和、积分限幅、
 *       dt<=0、NaN/Inf、reset、上下限交换。
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/pid_calc.h"
}

static PidCalcConfig_t make_cfg(void)
{
    PidCalcConfig_t c;

    c.kp = 1.0f;
    c.ki = 0.0f;
    c.kd = 0.0f;
    c.out_min = -100.0f;
    c.out_max = 100.0f;
    c.integral_limit = 0.0f;
    c.deriv_lpf_alpha = 0.0f;
    return c;
}

static void test_proportional(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.kp = 2.0f;
    pid_calc_init(&s, &c);

    float out = pid_calc_step(&s, 1.0f, 0.0f, 1.0f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, out);
}

static void test_integral_accumulates(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.kp = 0.0f;
    c.ki = 1.0f;
    pid_calc_init(&s, &c);

    for (int k = 0; k < 4; k++)
        (void)pid_calc_step(&s, 1.0f, 0.0f, 0.5f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, s.integral);
}

static void test_derivative_on_measurement(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.kp = 0.0f;
    c.ki = 0.0f;
    c.kd = 1.0f;
    pid_calc_init(&s, &c);

    /* 第一帧无历史, 微分 0 */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f,
                             pid_calc_step(&s, 0.0f, 0.0f, 1.0f, &ok));
    TEST_ASSERT_TRUE(ok);

    /* 测量值上升 -> 负微分 */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.0f,
                             pid_calc_step(&s, 0.0f, 1.0f, 1.0f, &ok));
    TEST_ASSERT_TRUE(ok);
}

static void test_output_clamp(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.kp = 10.0f;
    c.out_min = -5.0f;
    c.out_max = 5.0f;
    pid_calc_init(&s, &c);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f,
                             pid_calc_step(&s, 1.0f, 0.0f, 1.0f, &ok));
    TEST_ASSERT_TRUE(ok);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, -5.0f,
                             pid_calc_step(&s, -1.0f, 0.0f, 1.0f, &ok));
    TEST_ASSERT_TRUE(ok);
}

static void test_conditional_anti_windup(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.kp = 1.0f;
    c.ki = 1.0f;
    c.out_min = -1.0f;
    c.out_max = 1.0f;
    pid_calc_init(&s, &c);

    for (int k = 0; k < 10; k++)
        (void)pid_calc_step(&s, 10.0f, 0.0f, 1.0f, &ok);

    /* 饱和期间积分不应累积 */
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.integral);
}

static void test_integral_limit(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.kp = 0.0f;
    c.ki = 1.0f;
    c.integral_limit = 2.0f;
    pid_calc_init(&s, &c);

    for (int k = 0; k < 10; k++)
        (void)pid_calc_step(&s, 1.0f, 0.0f, 1.0f, &ok);

    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, s.integral);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, s.cfg.ki * s.integral);
}

static void test_dt_zero_rejected(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = true;

    pid_calc_init(&s, &c);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f,
                             pid_calc_step(&s, 1.0f, 0.0f, 0.0f, &ok));
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.integral);
}

static void test_nan_input_rejected(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = true;

    pid_calc_init(&s, &c);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f,
                             pid_calc_step(&s, NAN, 0.0f, 1.0f, &ok));
    TEST_ASSERT_FALSE(ok);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f,
                             pid_calc_step(&s, 1.0f, INFINITY, 1.0f, &ok));
    TEST_ASSERT_FALSE(ok);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.integral);
}

static void test_reset(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.ki = 1.0f;
    pid_calc_init(&s, &c);

    (void)pid_calc_step(&s, 1.0f, 0.0f, 1.0f, &ok);
    TEST_ASSERT_TRUE(s.integral > 0.0f);

    pid_calc_reset(&s);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.integral);
    TEST_ASSERT_TRUE(s.first);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.deriv);
}

static void test_swap_inverted_limits(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c = make_cfg();
    bool ok = false;

    c.kp = 10.0f;
    c.out_min = 5.0f;
    c.out_max = -5.0f;
    pid_calc_init(&s, &c);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, -5.0f, s.cfg.out_min);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, s.cfg.out_max);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f,
                             pid_calc_step(&s, 1.0f, 0.0f, 1.0f, &ok));
    TEST_ASSERT_TRUE(ok);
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
    RUN_TEST(test_proportional);
    RUN_TEST(test_integral_accumulates);
    RUN_TEST(test_derivative_on_measurement);
    RUN_TEST(test_output_clamp);
    RUN_TEST(test_conditional_anti_windup);
    RUN_TEST(test_integral_limit);
    RUN_TEST(test_dt_zero_rejected);
    RUN_TEST(test_nan_input_rejected);
    RUN_TEST(test_reset);
    RUN_TEST(test_swap_inverted_limits);
    return UNITY_END();
}

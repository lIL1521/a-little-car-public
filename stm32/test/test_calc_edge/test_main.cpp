/*
 * 跨模块异常/压力测试
 * 覆盖: 确定性伪随机输入、NaN/Inf/极大值/零值注入、突然归零序列。
 * 目标: 任何输入下不崩溃, 输出保持有限/有界。
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/battery_calc.h"
#include "calc/motion_calc.h"
#include "calc/pid_calc.h"
#include "calc/attitude_calc.h"
}

static uint32_t s_seed;

static uint32_t lcg_next(void)
{
    s_seed = s_seed * 1664525u + 1013904223u;
    return s_seed;
}

static float rand_range(float lo, float hi)
{
    float u = (float)(lcg_next() >> 8) / 16777216.0f;
    return lo + (hi - lo) * u;
}

/* 周期性注入极端值 */
static float poison(float normal, uint32_t k)
{
    switch (k % 23u)
    {
    case 0:  return NAN;
    case 5:  return INFINITY;
    case 11: return -INFINITY;
    case 17: return 0.0f;
    case 21: return 1.0e9f;
    default: return normal;
    }
}

static void test_battery_random_inputs(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c;

    battery_calc_default_config(&c);
    c.nominal_capacity_mah = 1000.0f;
    c.current_max_a = 5.0f;
    c.max_gap_ms = 60000;
    c.interval_min_ms = 100;
    c.interval_max_ms = 1000;

    battery_calc_init(&s, &c, 1, 0.0f);

    for (uint32_t k = 0; k < 3000; k++)
    {
        float v[1] = { poison(rand_range(-2.0f, 20.0f), k), };
        float i[1] = { poison(rand_range(-10.0f, 10.0f), k + 7u), };
        uint32_t dt = lcg_next() % 120000u;

        BatterySampleStatus_t st = battery_calc_update(&s, v, i, 1, dt);

        TEST_ASSERT_TRUE(st >= BATTERY_SAMPLE_OK && st <= BATTERY_SAMPLE_GAP);
        TEST_ASSERT_TRUE(isfinite(s.used_mah));
        TEST_ASSERT_TRUE(s.used_mah >= 0.0f && s.used_mah <= c.nominal_capacity_mah);
        TEST_ASSERT_TRUE(isfinite(s.soc_pct));
        TEST_ASSERT_TRUE(s.soc_pct >= 0.0f && s.soc_pct <= 100.0f);
        TEST_ASSERT_TRUE(s.interval_ms >= c.interval_min_ms);
        TEST_ASSERT_TRUE(s.interval_ms <= c.interval_max_ms);
        TEST_ASSERT_TRUE(isfinite(s.total_current_a));
        TEST_ASSERT_TRUE(isfinite(s.pack_voltage_v));
    }
}

static void test_battery_sudden_zero_sequence(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c;

    battery_calc_default_config(&c);
    c.nominal_capacity_mah = 1000.0f;
    c.current_max_a = 5.0f;

    battery_calc_init(&s, &c, 3, 0.0f);

    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 1.0f, 1.0f};
    float prev = 0.0f;

    for (int k = 0; k < 3; k++)
        (void)battery_calc_update(&s, v, i, 3, 1000);

    for (int step = 0; step < 40; step++)
    {
        if (step == 3)  i[0] = 0.0f;
        if (step == 6)  i[1] = 0.0f;
        if (step == 9)  i[2] = 0.0f;
        if (step == 12) i[0] = NAN;
        if (step == 15) i[0] = 0.0f;
        if (step == 18) i[0] = i[1] = i[2] = 1.0f;
        if (step == 20) i[0] = INFINITY;

        (void)battery_calc_update(&s, v, i, 3, 1000);

        TEST_ASSERT_TRUE(isfinite(s.used_mah));
        TEST_ASSERT_TRUE(s.used_mah >= prev);
        prev = s.used_mah;
    }
}

static void test_pid_random_inputs(void)
{
    PidCalcState_t s;
    PidCalcConfig_t c;

    c.kp = 1.0f;
    c.ki = 0.1f;
    c.kd = 0.01f;
    c.out_min = -10.0f;
    c.out_max = 10.0f;
    c.integral_limit = 10.0f;
    c.deriv_lpf_alpha = 0.1f;

    pid_calc_init(&s, &c);

    for (uint32_t k = 0; k < 3000; k++)
    {
        float sp = poison(rand_range(-5.0f, 5.0f), k);
        float mv = poison(rand_range(-5.0f, 5.0f), k + 3u);
        float dt = poison(rand_range(0.0f, 0.1f), k + 9u);
        bool ok = false;

        float out = pid_calc_step(&s, sp, mv, dt, &ok);

        if (ok)
        {
            TEST_ASSERT_TRUE(isfinite(out));
            TEST_ASSERT_TRUE(out >= c.out_min && out <= c.out_max);
        }
        else
        {
            TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out);
        }
        TEST_ASSERT_TRUE(isfinite(s.integral));
    }
}

static void test_attitude_random_inputs(void)
{
    AttitudeMahonyState_t s;
    float gyro[3];
    float accel[3];

    attitude_mahony_init(&s, 2.0f, 0.1f);

    for (uint32_t k = 0; k < 3000; k++)
    {
        for (int i = 0; i < 3; i++)
        {
            gyro[i]  = poison(rand_range(-2.0f, 2.0f), k + (uint32_t)i);
            accel[i] = poison(rand_range(-2.0f, 2.0f), k + 31u + (uint32_t)i);
        }

        float dt = poison(rand_range(0.0f, 0.05f), k + 47u);
        bool ok = attitude_mahony_step(&s, gyro, accel, dt);

        TEST_ASSERT_TRUE(isfinite(s.q[0]));
        TEST_ASSERT_TRUE(isfinite(s.q[1]));
        TEST_ASSERT_TRUE(isfinite(s.q[2]));
        TEST_ASSERT_TRUE(isfinite(s.q[3]));

        float n = sqrtf(s.q[0] * s.q[0] + s.q[1] * s.q[1] +
                        s.q[2] * s.q[2] + s.q[3] * s.q[3]);
        TEST_ASSERT_TRUE(isfinite(n));

        if (ok)
            TEST_ASSERT_FLOAT_WITHIN(0.0005f, 1.0f, n);
    }
}

static void test_motion_random_inputs(void)
{
    MotionCalcState_t s;
    MotionCalcConfig_t c;

    c.gear_ratio = 18.8f;
    c.encoder_cpr = 44.0f;
    c.output_circumference_m = 0.1f;
    c.no_load_output_rpm = 530.0f;
    c.max_count_rate = 100000.0f;

    motion_calc_init(&s, &c);

    for (uint32_t k = 0; k < 3000; k++)
    {
        int32_t delta = (int32_t)lcg_next();
        uint32_t dt = lcg_next() % 1001u;
        bool ok = motion_calc_update(&s, delta, dt);

        TEST_ASSERT_TRUE(isfinite(s.rpm_motor));
        TEST_ASSERT_TRUE(isfinite(s.rpm_output));
        TEST_ASSERT_TRUE(isfinite(s.linear_mps));
        TEST_ASSERT_TRUE(s.direction >= -1 && s.direction <= 1);

        if (ok)
            TEST_ASSERT_TRUE(fabsf(s.duty) <= 1.0f);
    }
}

static void test_mix_random_inputs(void)
{
    for (uint32_t k = 0; k < 3000; k++)
    {
        float f = poison(rand_range(-2.0f, 2.0f), k);
        float t = poison(rand_range(-2.0f, 2.0f), k + 5u);
        float l = 0.0f, r = 0.0f;

        bool ok = motion_mix_differential(f, t, &l, &r);

        TEST_ASSERT_TRUE(isfinite(l));
        TEST_ASSERT_TRUE(isfinite(r));
        TEST_ASSERT_TRUE(l >= -1.0f && l <= 1.0f);
        TEST_ASSERT_TRUE(r >= -1.0f && r <= 1.0f);

        if (!ok)
        {
            TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, l);
            TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, r);
        }
    }
}

void setUp(void)
{
    s_seed = 0x12345678u;
}

void tearDown(void)
{
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_battery_random_inputs);
    RUN_TEST(test_battery_sudden_zero_sequence);
    RUN_TEST(test_pid_random_inputs);
    RUN_TEST(test_attitude_random_inputs);
    RUN_TEST(test_motion_random_inputs);
    RUN_TEST(test_mix_random_inputs);
    return UNITY_END();
}

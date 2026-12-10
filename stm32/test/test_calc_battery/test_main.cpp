/*
 * 电池容量/功率计算测试
 * 覆盖: 库仑计、充电回退、NaN/Inf、尖峰、单路突降零、全零空载、
 *       电压塌陷/中值、dt=0/巨大间隔、容量钳位、自适应间隔。
 */
#include <unity.h>
#include <math.h>
#include <string.h>

extern "C" {
#include "calc/battery_calc.h"
}

static BatteryCalcConfig_t make_cfg(void)
{
    BatteryCalcConfig_t c;

    battery_calc_default_config(&c);
    c.nominal_capacity_mah = 1000.0f;
    c.voltage_min_v        = 6.0f;
    c.voltage_max_v        = 13.0f;
    c.current_max_a        = 5.0f;
    c.zero_epsilon_a       = 0.05f;
    c.zero_confirm_samples = 3;
    c.max_gap_ms           = 60000;
    c.interval_min_ms      = 100;
    c.interval_max_ms      = 1000;
    c.interval_slew_ratio  = 0.5f;
    c.soc_low_pct          = 20.0f;
    c.soc_critical_pct     = 5.0f;
    return c;
}

static void test_init_state(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();

    battery_calc_init(&s, &c, 3, 0.0f);

    TEST_ASSERT_EQUAL_UINT8(3, s.channel_count);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.used_mah);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1000.0f, s.remaining_mah);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, s.soc_pct);
    TEST_ASSERT_EQUAL_UINT32(1000, s.interval_ms);
    TEST_ASSERT_FALSE(s.pack_valid);
}

static void test_one_amp_one_hour(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);

    /* 360 x 10s = 1h, 1A 总电流 -> 1000mAh */
    for (int k = 0; k < 360; k++)
        (void)battery_calc_update(&s, v, i, 3, 10000);

    TEST_ASSERT_FLOAT_WITHIN(1.0f, 1000.0f, s.used_mah);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 0.0f, s.remaining_mah);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, s.soc_pct);
}

static void test_charge_negative_current(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {-0.5f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 100.0f);

    /* 0.5A x 600s = 83.33mAh */
    for (int k = 0; k < 600; k++)
        (void)battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_FLOAT_WITHIN(1.0f, 16.67f, s.used_mah);
}

static void test_nan_current_rejected_and_held(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};
    float before;

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    before = s.used_mah;
    i[0] = NAN;

    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_REJECTED_FINITE, st);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, s.total_current_a);
    TEST_ASSERT_TRUE(s.reject_count > 0);
    TEST_ASSERT_TRUE(s.used_mah > before);
}

static void test_inf_current_rejected(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {INFINITY, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);

    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_REJECTED_FINITE, st);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.used_mah);
    TEST_ASSERT_TRUE(s.reject_count > 0);
}

static void test_current_spike_rejected(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    i[0] = 10.0f; /* > current_max_a 5A */

    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_REJECTED_CURRENT, st);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, s.total_current_a);
    TEST_ASSERT_TRUE(s.reject_count > 0);
}

static void test_single_channel_zero_hold(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 1.0f, 1.0f};

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    i[2] = 0.0f;

    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 1000);
    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_ZERO_HOLD, st);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 3.0f, s.total_current_a);

    st = battery_calc_update(&s, v, i, 3, 1000);
    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_ZERO_HOLD, st);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 3.0f, s.total_current_a);

    /* 第 3 帧确认, 接受零 */
    st = battery_calc_update(&s, v, i, 3, 1000);
    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_OK, st);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.0f, s.total_current_a);
    TEST_ASSERT_TRUE(s.zero_hold_count >= 2);
}

static void test_all_channels_zero_idle(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 1.0f, 1.0f};

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    i[0] = i[1] = i[2] = 0.0f;

    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_OK, st);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.total_current_a);
    TEST_ASSERT_EQUAL_UINT32(0, s.zero_hold_count);
}

static void test_voltage_nan_rejected(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {NAN, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    /* 单路 NaN 被忽略, 其余两路中值仍可算 */
    TEST_ASSERT_TRUE(s.pack_valid);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 12.0f, s.pack_voltage_v);

    v[0] = v[1] = v[2] = NAN;
    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_REJECTED_VOLTAGE, st);
    TEST_ASSERT_FALSE(s.pack_valid);
}

static void test_voltage_outlier_ignored(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 0.0f, 12.5f};
    float i[3] = {0.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_TRUE(s.pack_valid);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 12.25f, s.pack_voltage_v);
}

static void test_dt_zero_no_integration(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);

    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 0);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_OK, st);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, s.used_mah);
    TEST_ASSERT_TRUE(s.sample_valid);
}

static void test_dt_gap_clamped(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);

    /* 120s > max_gap_ms 60s */
    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 120000);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_GAP, st);
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 16.667f, s.used_mah);
    TEST_ASSERT_EQUAL_UINT32(1, s.gap_count);
}

static void test_capacity_clamp(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 990.0f);

    for (int k = 0; k < 100; k++)
        (void)battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1000.0f, s.used_mah);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s.remaining_mah);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, s.soc_pct);
}

static void test_adaptive_interval_gradual_decrease(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {5.0f, 5.0f, 5.0f};
    uint32_t prev;

    battery_calc_init(&s, &c, 3, 0.0f);

    prev = s.interval_ms;
    (void)battery_calc_update(&s, v, i, 3, 1000);

    /* 第一步最多变化 50%, 不能直接跳到下限 */
    TEST_ASSERT_TRUE(s.interval_ms < prev);
    TEST_ASSERT_TRUE(s.interval_ms > c.interval_min_ms);
    TEST_ASSERT_TRUE(s.interval_ms >= (uint32_t)(prev * 0.5f));

    for (int k = 0; k < 100; k++)
    {
        (void)battery_calc_update(&s, v, i, 3, 1000);
        TEST_ASSERT_TRUE(s.interval_ms <= prev);
        TEST_ASSERT_TRUE(s.interval_ms >= c.interval_min_ms);
        TEST_ASSERT_TRUE(s.interval_ms <= c.interval_max_ms);
        prev = s.interval_ms;
    }

    TEST_ASSERT_EQUAL_UINT32(c.interval_min_ms, s.interval_ms);
}

static void test_low_soc_forces_fast_sampling(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {0.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 960.0f); /* SOC 4% < critical 5% */

    for (int k = 0; k < 20; k++)
        (void)battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4.0f, s.soc_pct);
    TEST_ASSERT_EQUAL_UINT32(c.interval_min_ms, s.interval_ms);
}

static void test_invalid_channel_count(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {0.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_REJECTED_ARG,
                      battery_calc_update(&s, v, i, 2, 1000));
    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_REJECTED_ARG,
                      battery_calc_update(&s, v, i, 0, 1000));
}

static void test_channel_recovers_after_zero_hold(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 1.0f, 1.0f};

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    i[0] = 0.0f;
    (void)battery_calc_update(&s, v, i, 3, 1000);
    TEST_ASSERT_EQUAL_UINT32(1, s.ch[0].zero_count);

    i[0] = 2.0f;
    BatterySampleStatus_t st = battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_EQUAL(BATTERY_SAMPLE_OK, st);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4.0f, s.total_current_a);
    TEST_ASSERT_EQUAL_UINT32(0, s.ch[0].zero_count);
}

static void test_remaining_time_prediction(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {1.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 500.0f);

    for (int k = 0; k < 200; k++)
        (void)battery_calc_update(&s, v, i, 3, 1000);

    /* remaining ~444mAh, 1A -> ~26.7min */
    TEST_ASSERT_TRUE(s.est_remaining_min > 20.0f);
    TEST_ASSERT_TRUE(s.est_remaining_min < 35.0f);
}

static void test_unknown_remaining_time_when_idle(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c = make_cfg();
    float v[3] = {12.0f, 12.0f, 12.0f};
    float i[3] = {0.0f, 0.0f, 0.0f};

    battery_calc_init(&s, &c, 3, 0.0f);
    (void)battery_calc_update(&s, v, i, 3, 1000);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.0f, s.est_remaining_min);
}

static void test_invalid_config_falls_back(void)
{
    BatteryCalcState_t s;
    BatteryCalcConfig_t c;

    memset(&c, 0, sizeof(c));

    battery_calc_init(&s, &c, 3, 0.0f);

    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2000.0f, s.cfg.nominal_capacity_mah);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2000.0f, s.remaining_mah);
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
    RUN_TEST(test_init_state);
    RUN_TEST(test_one_amp_one_hour);
    RUN_TEST(test_charge_negative_current);
    RUN_TEST(test_nan_current_rejected_and_held);
    RUN_TEST(test_inf_current_rejected);
    RUN_TEST(test_current_spike_rejected);
    RUN_TEST(test_single_channel_zero_hold);
    RUN_TEST(test_all_channels_zero_idle);
    RUN_TEST(test_voltage_nan_rejected);
    RUN_TEST(test_voltage_outlier_ignored);
    RUN_TEST(test_dt_zero_no_integration);
    RUN_TEST(test_dt_gap_clamped);
    RUN_TEST(test_capacity_clamp);
    RUN_TEST(test_adaptive_interval_gradual_decrease);
    RUN_TEST(test_low_soc_forces_fast_sampling);
    RUN_TEST(test_invalid_channel_count);
    RUN_TEST(test_channel_recovers_after_zero_hold);
    RUN_TEST(test_remaining_time_prediction);
    RUN_TEST(test_unknown_remaining_time_when_idle);
    RUN_TEST(test_invalid_config_falls_back);
    return UNITY_END();
}

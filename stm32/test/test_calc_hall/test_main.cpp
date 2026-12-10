/*
 * 霍尔方波测速测试
 * 覆盖: 首边沿起算、周期→转速→线速度、限幅、超时归零、超时后重新起算
 */
#include <unity.h>

extern "C" {
#include "calc/hall_speed_calc.h"
}

void setUp(void) {}
void tearDown(void) {}

static HallSpeedState_t make_ctx(void)
{
    HallSpeedState_t s;
    HallSpeedConfig_t cfg = {
        1.0f,      /* 每转 1 个脉冲 */
        0.204f,    /* 轮周长 */
        0.0f,      /* 关闭限幅 */
        500000u,   /* 500ms 超时 */
    };

    hall_speed_init(&s, &cfg);
    return s;
}

/* 单个边沿只起算, 不出速度 */
static void test_first_edge_only_arms(void)
{
    HallSpeedState_t s = make_ctx();

    TEST_ASSERT_TRUE(hall_speed_on_edge(&s, 1000u, 1));
    TEST_ASSERT_TRUE(s.ready);
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_EQUAL_UINT32(1u, s.pulse_count);
    TEST_ASSERT_EQUAL_INT(1, s.dir);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, s.speed_mps);
}

/* 204ms 周期 = 4.902Hz = 294.1rpm = 1.0m/s */
static void test_period_to_speed(void)
{
    HallSpeedState_t s = make_ctx();

    hall_speed_on_edge(&s, 1000u, 1);
    hall_speed_on_edge(&s, 205000u, 1);   /* 204ms */

    TEST_ASSERT_EQUAL_UINT32(204000u, s.period_us);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 4.902f, s.freq_hz);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 294.1f, s.rpm);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, s.speed_mps);
}

/* 反向: 同样的周期, 速度取负 */
static void test_reverse_direction(void)
{
    HallSpeedState_t s = make_ctx();

    hall_speed_on_edge(&s, 1000u, -1);
    hall_speed_on_edge(&s, 205000u, -1);

    TEST_ASSERT_EQUAL_INT(-1, s.dir);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -1.0f, s.speed_mps);
}

/* max_speed_mps 生效 */
static void test_speed_clamped(void)
{
    HallSpeedState_t s;
    HallSpeedConfig_t cfg = { 1.0f, 1.0f, 0.5f, 500000u };

    hall_speed_init(&s, &cfg);
    hall_speed_on_edge(&s, 0u, 1);
    hall_speed_on_edge(&s, 10000u, 1);    /* 100Hz → 100m/s, 应限到 0.5 */

    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.5f, s.speed_mps);
}

/* 超时无脉冲: 归零并失效; 下一个边沿重新起算 */
static void test_timeout_resets(void)
{
    HallSpeedState_t s = make_ctx();

    hall_speed_on_edge(&s, 0u, 1);
    hall_speed_on_edge(&s, 204000u, 1);
    TEST_ASSERT_TRUE(hall_speed_tick(&s, 500000u));

    TEST_ASSERT_FALSE(hall_speed_tick(&s, 704001u));
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_FALSE(s.ready);
    TEST_ASSERT_EQUAL_INT(0, s.dir);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, s.speed_mps);

    TEST_ASSERT_TRUE(hall_speed_on_edge(&s, 800000u, 1));
    TEST_ASSERT_TRUE(s.ready);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, s.speed_mps);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_first_edge_only_arms);
    RUN_TEST(test_period_to_speed);
    RUN_TEST(test_reverse_direction);
    RUN_TEST(test_speed_clamped);
    RUN_TEST(test_timeout_resets);
    return UNITY_END();
}

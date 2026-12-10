/*
 * 姿态计算测试
 * 覆盖: 四元数→欧拉角(单位/横滚/俯仰/偏航/非归一化/零/NaN)、
 *       Mahony 静止、零加速度、NaN、dt=0、模长保持、零四元数复位。
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/attitude_calc.h"
}

#define PI_F 3.14159265358979f
#define SQRT1_2 0.70710678118f

static void test_identity_euler(void)
{
    float q[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float r, p, y;

    TEST_ASSERT_TRUE(attitude_quat_to_euler(q, &r, &p, &y));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, r);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, p);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, y);
}

static void test_yaw_90(void)
{
    float q[4] = {0.0f, 0.0f, SQRT1_2, SQRT1_2};
    float r, p, y;

    TEST_ASSERT_TRUE(attitude_quat_to_euler(q, &r, &p, &y));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, r);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, p);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, PI_F * 0.5f, y);
}

static void test_roll_90(void)
{
    float q[4] = {SQRT1_2, 0.0f, 0.0f, SQRT1_2};
    float r, p, y;

    TEST_ASSERT_TRUE(attitude_quat_to_euler(q, &r, &p, &y));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, PI_F * 0.5f, r);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, p);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, y);
}

static void test_pitch_90(void)
{
    float q[4] = {0.0f, SQRT1_2, 0.0f, SQRT1_2};
    float r, p, y;

    TEST_ASSERT_TRUE(attitude_quat_to_euler(q, &r, &p, &y));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, PI_F * 0.5f, p);
    /* 俯仰 ±90° 为万向节锁, roll/yaw 在 0 / ±π 间不唯一 */
    TEST_ASSERT_TRUE(fabsf(r) < 0.001f ||
                     fabsf(fabsf(r) - PI_F) < 0.001f);
    TEST_ASSERT_TRUE(fabsf(y) < 0.001f ||
                     fabsf(fabsf(y) - PI_F) < 0.001f);
}

static void test_unnormalized_quat(void)
{
    float q[4] = {0.0f, 0.0f, 0.0f, 2.0f};
    float r, p, y;

    TEST_ASSERT_TRUE(attitude_quat_to_euler(q, &r, &p, &y));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, r);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, p);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, y);
}

static void test_zero_quat_rejected(void)
{
    float q[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float r = 1.0f, p = 1.0f, y = 1.0f;

    TEST_ASSERT_FALSE(attitude_quat_to_euler(q, &r, &p, &y));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, r);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, p);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, y);
}

static void test_nan_quat_rejected(void)
{
    float q[4] = {NAN, 0.0f, 0.0f, 1.0f};
    float r, p, y;

    TEST_ASSERT_FALSE(attitude_quat_to_euler(q, &r, &p, &y));
}

static void test_mahony_static_gravity(void)
{
    AttitudeMahonyState_t s;
    float gyro[3]  = {0.0f, 0.0f, 0.0f};
    float accel[3] = {0.0f, 0.0f, 1.0f};

    attitude_mahony_init(&s, 2.0f, 0.0f);
    TEST_ASSERT_TRUE(attitude_mahony_step(&s, gyro, accel, 0.01f));

    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, s.q[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, s.q[1]);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, s.q[2]);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 1.0f, s.q[3]);
}

static void test_mahony_zero_accel_rejected(void)
{
    AttitudeMahonyState_t s;
    float gyro[3]  = {0.0f, 0.0f, 0.0f};
    float zero[3]  = {0.0f, 0.0f, 0.0f};
    float q_before[4];

    attitude_mahony_init(&s, 2.0f, 0.0f);
    for (int i = 0; i < 4; i++)
        q_before[i] = s.q[i];

    TEST_ASSERT_FALSE(attitude_mahony_step(&s, gyro, zero, 0.01f));

    for (int i = 0; i < 4; i++)
        TEST_ASSERT_FLOAT_WITHIN(0.0001f, q_before[i], s.q[i]);
}

static void test_mahony_nan_gyro_rejected(void)
{
    AttitudeMahonyState_t s;
    float gyro[3]  = {NAN, 0.0f, 0.0f};
    float accel[3] = {0.0f, 0.0f, 1.0f};

    attitude_mahony_init(&s, 2.0f, 0.0f);

    TEST_ASSERT_FALSE(attitude_mahony_step(&s, gyro, accel, 0.01f));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.0f, s.q[3]);
}

static void test_mahony_dt_zero_rejected(void)
{
    AttitudeMahonyState_t s;
    float gyro[3]  = {0.0f, 0.0f, 0.0f};
    float accel[3] = {0.0f, 0.0f, 1.0f};

    attitude_mahony_init(&s, 2.0f, 0.0f);

    TEST_ASSERT_FALSE(attitude_mahony_step(&s, gyro, accel, 0.0f));
}

static void test_mahony_norm_preserved(void)
{
    AttitudeMahonyState_t s;
    float gyro[3]  = {0.01f, 0.02f, 0.03f};
    float accel[3] = {0.0f, 0.0f, 1.0f};

    attitude_mahony_init(&s, 2.0f, 0.0f);

    for (int k = 0; k < 1000; k++)
        TEST_ASSERT_TRUE(attitude_mahony_step(&s, gyro, accel, 0.01f));

    float n = sqrtf(s.q[0] * s.q[0] + s.q[1] * s.q[1] +
                    s.q[2] * s.q[2] + s.q[3] * s.q[3]);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 1.0f, n);
}

static void test_mahony_correction_direction(void)
{
    AttitudeMahonyState_t s;
    float gyro[3]  = {0.0f, 0.0f, 0.0f};
    float accel[3] = {0.0f, 1.0f, 0.0f}; /* 俯仰前倾 */

    attitude_mahony_init(&s, 2.0f, 0.0f);

    TEST_ASSERT_TRUE(attitude_mahony_step(&s, gyro, accel, 0.01f));
    /* 绕 x 轴修正 -> 四元数 x 分量(q[0])应增大 */
    TEST_ASSERT_TRUE(s.q[0] > 0.0f);
}

static void test_mahony_zero_quat_reset(void)
{
    AttitudeMahonyState_t s;
    float gyro[3]  = {0.0f, 0.0f, 0.0f};
    float accel[3] = {0.0f, 0.0f, 1.0f};

    attitude_mahony_init(&s, 2.0f, 0.0f);
    s.q[0] = s.q[1] = s.q[2] = s.q[3] = 0.0f;

    TEST_ASSERT_FALSE(attitude_mahony_step(&s, gyro, accel, 0.01f));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.0f, s.q[3]);

    /* 复位后下一帧应恢复正常 */
    TEST_ASSERT_TRUE(attitude_mahony_step(&s, gyro, accel, 0.01f));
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
    RUN_TEST(test_identity_euler);
    RUN_TEST(test_yaw_90);
    RUN_TEST(test_roll_90);
    RUN_TEST(test_pitch_90);
    RUN_TEST(test_unnormalized_quat);
    RUN_TEST(test_zero_quat_rejected);
    RUN_TEST(test_nan_quat_rejected);
    RUN_TEST(test_mahony_static_gravity);
    RUN_TEST(test_mahony_zero_accel_rejected);
    RUN_TEST(test_mahony_nan_gyro_rejected);
    RUN_TEST(test_mahony_dt_zero_rejected);
    RUN_TEST(test_mahony_norm_preserved);
    RUN_TEST(test_mahony_correction_direction);
    RUN_TEST(test_mahony_zero_quat_reset);
    return UNITY_END();
}

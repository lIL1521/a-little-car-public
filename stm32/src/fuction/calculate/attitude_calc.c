/*
 * 姿态计算 (纯 C)
 */
#include "calc/attitude_calc.h"
#include "calc/calc_guard.h"

#include <math.h>
#include <string.h>

#define ATTITUDE_EPS             1e-6f
#define ATTITUDE_INTEGRAL_LIMIT  10.0f

bool attitude_quat_normalize(float q[4])
{
    float n;
    float inv;

    if (q == NULL)
        return false;

    if (!calc_is_finite(q[0]) || !calc_is_finite(q[1]) ||
        !calc_is_finite(q[2]) || !calc_is_finite(q[3]))
        return false;

    n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!calc_is_finite(n) || n < ATTITUDE_EPS)
        return false;

    inv = 1.0f / n;
    q[0] *= inv;
    q[1] *= inv;
    q[2] *= inv;
    q[3] *= inv;
    return true;
}

bool attitude_quat_to_euler(const float q_in[4],
                            float *roll,
                            float *pitch,
                            float *yaw)
{
    float q[4];
    float x, y, z, w;
    float r, p, yw;
    float sinp;

    if (roll != NULL)  *roll  = 0.0f;
    if (pitch != NULL) *pitch = 0.0f;
    if (yaw != NULL)   *yaw   = 0.0f;

    if (q_in == NULL || roll == NULL || pitch == NULL || yaw == NULL)
        return false;

    q[0] = q_in[0];
    q[1] = q_in[1];
    q[2] = q_in[2];
    q[3] = q_in[3];

    if (!attitude_quat_normalize(q))
        return false;

    x = q[0];
    y = q[1];
    z = q[2];
    w = q[3];

    r = atan2f(2.0f * (w * x + y * z),
               1.0f - 2.0f * (x * x + y * y));
    sinp = 2.0f * (w * y - z * x);
    p = asinf(calc_clampf(sinp, -1.0f, 1.0f));
    yw = atan2f(2.0f * (w * z + x * y),
                1.0f - 2.0f * (y * y + z * z));

    if (!calc_is_finite(r) || !calc_is_finite(p) || !calc_is_finite(yw))
        return false;

    *roll  = r;
    *pitch = p;
    *yaw   = yw;
    return true;
}

void attitude_mahony_init(AttitudeMahonyState_t *s, float kp, float ki)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    s->q[3] = 1.0f;
    s->kp = calc_is_finite(kp) ? kp : 0.0f;
    s->ki = calc_is_finite(ki) ? ki : 0.0f;
    s->initialized = true;
}

bool attitude_mahony_step(AttitudeMahonyState_t *s,
                          const float gyro[3],
                          const float accel[3],
                          float dt_s)
{
    float ax, ay, az;
    float norm;
    float q0, q1, q2, q3;
    float vx, vy, vz;
    float ex, ey, ez;
    float gx, gy, gz;
    float half;
    float n0, n1, n2, n3;

    if (s == NULL || gyro == NULL || accel == NULL)
        return false;

    if (!s->initialized)
        attitude_mahony_init(s, 2.0f, 0.0f);

    if (!calc_is_finite3(gyro) || !calc_is_finite3(accel) ||
        !calc_is_finite(dt_s) || dt_s <= 0.0f)
        return false;

    /* 四元数损坏: 重置为单位四元数, 本帧拒绝 */
    if (!attitude_quat_normalize(s->q))
    {
        attitude_mahony_init(s, s->kp, s->ki);
        return false;
    }

    /* 加速度模为 0: 无重力参考, 跳过本帧 */
    norm = sqrtf(accel[0] * accel[0] +
                 accel[1] * accel[1] +
                 accel[2] * accel[2]);
    if (!calc_is_finite(norm) || norm < ATTITUDE_EPS)
        return false;

    ax = accel[0] / norm;
    ay = accel[1] / norm;
    az = accel[2] / norm;

    q0 = s->q[0];
    q1 = s->q[1];
    q2 = s->q[2];
    q3 = s->q[3];

    /* 当前姿态下的重力参考方向 */
    vx = 2.0f * (q1 * q3 - q0 * q2);
    vy = 2.0f * (q0 * q1 + q2 * q3);
    vz = q0 * q0 - q1 * q1 - q2 * q2 + q3 * q3;

    /* 误差 = 测量 × 参考 */
    ex = ay * vz - az * vy;
    ey = az * vx - ax * vz;
    ez = ax * vy - ay * vx;

    s->integral[0] = calc_clampf(s->integral[0] + s->ki * ex * dt_s,
                                 -ATTITUDE_INTEGRAL_LIMIT, ATTITUDE_INTEGRAL_LIMIT);
    s->integral[1] = calc_clampf(s->integral[1] + s->ki * ey * dt_s,
                                 -ATTITUDE_INTEGRAL_LIMIT, ATTITUDE_INTEGRAL_LIMIT);
    s->integral[2] = calc_clampf(s->integral[2] + s->ki * ez * dt_s,
                                 -ATTITUDE_INTEGRAL_LIMIT, ATTITUDE_INTEGRAL_LIMIT);

    gx = gyro[0] + s->kp * ex + s->integral[0];
    gy = gyro[1] + s->kp * ey + s->integral[1];
    gz = gyro[2] + s->kp * ez + s->integral[2];

    /* 一阶积分: q_dot = 0.5 * q ⊗ (gx,gy,gz,0)
     * 四元数顺序固定为 (x,y,z,w); 使用积分前的值避免同帧更新顺序误差。
     * 原 fp_calc 实现把 (w,x,y,z) 的公式套到 (x,y,z,w) 上, 方向会错位。 */
    half = 0.5f * dt_s;
    n0 = q0 + half * ( q3 * gx + q1 * gz - q2 * gy);
    n1 = q1 + half * ( q3 * gy - q0 * gz + q2 * gx);
    n2 = q2 + half * ( q3 * gz + q0 * gy - q1 * gx);
    n3 = q3 + half * (-q0 * gx - q1 * gy - q2 * gz);

    s->q[0] = n0;
    s->q[1] = n1;
    s->q[2] = n2;
    s->q[3] = n3;

    if (!attitude_quat_normalize(s->q))
    {
        attitude_mahony_init(s, s->kp, s->ki);
        return false;
    }

    return true;
}

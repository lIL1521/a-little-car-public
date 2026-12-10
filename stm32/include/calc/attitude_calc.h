#ifndef ATTITUDE_CALC_H
#define ATTITUDE_CALC_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 姿态计算 (纯函数, 主机可测)
 * - 四元数 (x,y,z,w) → 欧拉角 (rad)
 * - Mahony 单步融合 (gyro + accel)
 * - 异常: 零四元数/NaN/Inf/零加速度/非法 dt → 拒绝, 不污染状态
 * ================================================================ */

typedef struct {
    float q[4];        /* x,y,z,w */
    float integral[3];
    float kp;
    float ki;
    bool initialized;
} AttitudeMahonyState_t;

/* 归一化四元数; 非有限或模长过小返回 false (不改写) */
bool attitude_quat_normalize(float q[4]);

/* 归一化后换算; 失败时 roll/pitch/yaw 置 0 并返回 false */
bool attitude_quat_to_euler(const float q[4],
                            float *roll,
                            float *pitch,
                            float *yaw);

void attitude_mahony_init(AttitudeMahonyState_t *s, float kp, float ki);

bool attitude_mahony_step(AttitudeMahonyState_t *s,
                          const float gyro[3],
                          const float accel[3],
                          float dt_s);

#ifdef __cplusplus
}
#endif

#endif /* ATTITUDE_CALC_H */

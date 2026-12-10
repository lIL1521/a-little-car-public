#ifndef SPEED_PI_CALC_H
#define SPEED_PI_CALC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 轮速环增量式 PI (纯 C, 主机可测)
 * - 内核: CMSIS-DSP arm_pid_f32 (y[n]=y[n-1]+A0*e[n]+A1*e[n-1]+A2*e[n-2])
 *   A0 = Kp + Ki, A1 = -Kp, A2 = 0
 *   Ki 为"每步"积分增益(已含采样周期), 不随 dt 变化
 * - 安全层: 输出限幅 + 抗饱和(限幅值回写历史输出) + 静摩擦补偿 + 转向死区
 * - 静摩擦补偿: 输出非零时叠加固定偏置(默认 0.12), 越过齿轮箱死区
 * - 减速非对称: 本模块只降 PWM, 主动制动交给 ABS/点刹层
 * ================================================================ */

/* 与 CMSIS arm_pid_instance_f32 内存布局一致 (7 x float32_t)
 * 独立声明以便主机侧编译, ARM 侧实调 arm_pid_f32 */
typedef struct {
    float A0;
    float A1;
    float A2;
    float state[3];
    float Kp;
    float Ki;
    float Kd;
} SpeedPiPidState_t;

typedef struct {
    float kp;
    float ki;
    float out_min;           /* -1 */
    float out_max;           /* +1 */
    float static_friction;   /* 0.12 静摩擦补偿偏置(输出非零时叠加) */
    float steer_deadband;    /* 0.05 转向指令死区 */
} SpeedPiConfig_t;

typedef struct {
    SpeedPiConfig_t cfg;
    SpeedPiPidState_t pid;
    float last_out;
    bool  ready;
} SpeedPiState_t;

/* cfg 为 NULL 时取默认值 */
void speed_pi_init(SpeedPiState_t *s, const SpeedPiConfig_t *cfg);

/* 清积分与历史输出, 保留 cfg (ABS 旁路时调用) */
void speed_pi_reset(SpeedPiState_t *s);

/* 单步: setpoint/meas 同单位(m/s 或占空均可, 只要一致)
 * 返回限幅后的占空比; ok=false 表示入参非法, 输出 0 且状态不推进 */
float speed_pi_step(SpeedPiState_t *s,
                    float setpoint,
                    float meas,
                    float dt_s,
                    bool *ok);

/* 转向死区: |x| < deadband 直接归零 */
float speed_pi_apply_deadband(float x, float deadband);

#ifdef __cplusplus
}
#endif

#endif /* SPEED_PI_CALC_H */

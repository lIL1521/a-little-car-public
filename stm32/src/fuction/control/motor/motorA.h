#ifndef __MOTOR_A_H
#define __MOTOR_A_H

#include "motor_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * motorA (左电机) 独立控制
 * - 方向: PD12 GPIO_OUT (1=正转, 0=反转/停)
 * - PWM:  PD14 = TIM4_CH3 (AF2), 21kHz
 * - FreeRTOS: 独立任务 + 命令队列, 周期取 g_fp_out.motor_l 入队消费
 */

/* 硬件初始化 (含共享 TIM4/ADC, 幂等) */
void motorA_init(void);

/* 设置 motorA: duty -1..1, 符号=方向 */
void motorA_set(float duty);

/* 停止 motorA (占空比 0, 方向脚归零) */
void motorA_stop(void);

/* FreeRTOS 任务封装 (动态分配): 命令队列 + 周期施加 g_fp_out.motor_l */
void motorA_start(void);
void motorA_stop_task(void);

#ifdef __cplusplus
}
#endif

#endif /* __MOTOR_A_H */
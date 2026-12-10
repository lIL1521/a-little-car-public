#ifndef __MOTOR_B_H
#define __MOTOR_B_H

#include "motor_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * motorB (右电机) 独立控制
 * - 方向: PD13 GPIO_OUT (1=正转, 0=反转/停)
 * - PWM:  PD15 = TIM4_CH4 (AF2), 21kHz
 * - FreeRTOS: 独立任务 + 命令队列, 周期取 g_fp_out.motor_r 入队消费
 */

/* 硬件初始化 (含共享 TIM4/ADC, 幂等) */
void motorB_init(void);

/* 设置 motorB: duty -1..1, 符号=方向 */
void motorB_set(float duty);

/* 停止 motorB (占空比 0, 方向脚归零) */
void motorB_stop(void);

/* FreeRTOS 任务封装 (动态分配): 命令队列 + 周期施加 g_fp_out.motor_r */
void motorB_start(void);
void motorB_stop_task(void);

#ifdef __cplusplus
}
#endif

#endif /* __MOTOR_B_H */
#ifndef __MOTOR_COMMON_H
#define __MOTOR_COMMON_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 电机公共定义 (motorA / motorB 共用)
 * - motorA: 方向 PD12 (GPIO_OUT, 1=正转), PWM PD14 = TIM4_CH3 (AF2)
 * - motorB: 方向 PD13 (GPIO_OUT, 1=正转), PWM PD15 = TIM4_CH4 (AF2)
 * - PWM: 84MHz/4/1000 = 21kHz, 占空比 0..MOTOR_PWM_PERIOD
 * - ADC: PC4 (ADC1_IN14), 预留测量口
 * - motorC 已撤销 (未预留口)
 * - FreeRTOS: 命令队列 xQueue, 各电机任务独立消费
 */

#define MOTOR_PWM_PERIOD  1000   /* ARR+1 = 1000 → 占空比直接用 0..1000 */

/* 队列命令: 单电机目标占空比 (符号=方向) */
typedef struct {
    float duty;      /* -1..1 */
} MotorCmd_t;

typedef struct {
    float duty;          /* 实际下发占空比 -1..1 */
    bool  hw_ok;         /* 硬件初始化成功 */
} MotorStatus_t;

/* 各电机状态 (motorA.c / motorB.c 各自维护) */
extern volatile MotorStatus_t g_motor_status_a;
extern volatile MotorStatus_t g_motor_status_b;

/* ── 共享硬件 (TIM4 + ADC1 + GPIOD), 由 motorA.c 定义, motorB.c 引用 ── */
bool motor_hw_init(void);            /* 幂等, A/B 共用 */
bool motor_hw_ready(void);
void motor_pwm_set(uint32_t channel, float duty);   /* channel: TIM_CHANNEL_3/4 */
void motor_adc_read(float *volt_v, bool *ok);       /* PC4 / ADC1_IN14 */

#ifdef __cplusplus
}
#endif

#endif /* __MOTOR_COMMON_H */
#ifndef __MOTOR_C_H
#define __MOTOR_C_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * motorC — 前齿条转向机构 (OPEN_MOTOR_C=1 才存在实现)
 * - 有刷直流 + 方向 GPIO + PWM, 接法与 motorA/B 相同 (DRV8870 单向反相)
 * - 引脚/定时器全部在 open_calc.h 配置, 未确认前 OPEN_MOTOR_C=0 → 不参与编译
 * - 不建任务: 由 motorcontrol 的 10ms 任务直写
 */
void motorC_init(void);
void motorC_set(float duty);   /* duty -1..1, 符号=方向 */
void motorC_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* __MOTOR_C_H */

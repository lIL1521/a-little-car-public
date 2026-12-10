#ifndef __MOTOR_TEST_H
#define __MOTOR_TEST_H

#include "io.h"   /* UartMoveData_t */

#ifdef __cplusplus
extern "C" {
#endif

/* 链路开关统一由 open_calc.h 的 OPEN_CTRL_OPENLOOP 决定 (单一事实源),
 * 本文件不再自带开关, 避免两层开关静默抵消。 */

/*
 * 电机测试 (初步): 仅驱动 motorA, 事件驱动
 * - 事件源: UART CMD_MOVE 解析完成 (uart_control_parse) 回调进入
 * - 映射: speed_y > 0 正转, < 0 反转; 幅值夹到 [-1, 1] (0 = 停)
 * - 内部仅调用 motor 抽象 (motorA_init / motorA_set)
 */
void motor_test_on_move(const UartMoveData_t *mv);

#define MOTOR_TEST_ON_MOVE(mv)  motor_test_on_move(mv)

#ifdef __cplusplus
}
#endif

#endif /* __MOTOR_TEST_H */

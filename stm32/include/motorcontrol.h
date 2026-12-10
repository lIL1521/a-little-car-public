#ifndef __MOTORCONTROL_H
#define __MOTORCONTROL_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * motorcontrol — 正式电机控制链路 (OPEN_CTRL_MAIN=1 时存在)
 *
 * 数据流: CMD_MOVE → cmd_motion_control_submit (uart_control)
 *         → 本模块 10ms 任务: fp_update → ABS/稳定/差速 → 左右占空
 *         → motorA(左后) / motorB(右后) / motorC(前齿条转向)
 *
 * 单任务 + 静态栈 (不占 configTOTAL_HEAP_SIZE), 直写 3 路执行机构。
 * 传感器宏开启但运行期数据无效时输出 0 (不下发), 见 open_calc.h §①。
 */

/* 初始化执行机构 + cmd_motion_control (幂等, 不建任务) */
bool motorcontrol_init(void);

/* 建任务 (静态栈); 需在 vTaskStartScheduler 之前调用 */
bool motorcontrol_start(void);

/* 停机: 三路归零 + 复位状态机 + 删任务 */
void motorcontrol_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* __MOTORCONTROL_H */

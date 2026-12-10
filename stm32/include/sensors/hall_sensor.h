#ifndef HALL_SENSOR_H
#define HALL_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

#include "calc/hall_speed_calc.h"

/* 临时调试日志开关: 0=关闭, 1=开启 (数值宏必须用 #if 判断) */
#ifndef HALL_SENSOR_LOG_EN
#define HALL_SENSOR_LOG_EN 1
#endif

/* 标定参数: PD10/PD11 = 同一编码器 A/B 相 (四倍频解码)
 * JGB37-520 默认: CPR 44 (四倍频后) × 18.8 减速比 = 827.2 边沿/轮圈 */
#ifndef HALL_SENSOR_PULSES_PER_REV
#define HALL_SENSOR_PULSES_PER_REV 827.2f
#endif
#ifndef HALL_SENSOR_WHEEL_CIRC_M
#define HALL_SENSOR_WHEEL_CIRC_M 0.204f
#endif
#ifndef HALL_SENSOR_MAX_MPS
#define HALL_SENSOR_MAX_MPS 1.5f
#endif
/* 方向若与实车相反, 改为 1 */
#ifndef HALL_SENSOR_DIR_INVERT
#define HALL_SENSOR_DIR_INVERT 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* PD10/PD11 = 同一编码器 A/B 相: GPIO 输入 + 双边沿中断 */
void hall_sensor_init(void);

/* 主循环调用: 消费中断事件并做超时判定, 1s 输出一次日志 */
void hall_sensor_poll(void);

/* 编码器状态只读访问; 未初始化返回 NULL */
const HallSpeedState_t *hall_sensor_state(void);

#ifdef __cplusplus
}
#endif

#endif /* HALL_SENSOR_H */

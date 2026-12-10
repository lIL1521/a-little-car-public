#ifndef POWER_ADC_H
#define POWER_ADC_H

#include <stdbool.h>
#include <stdint.h>

/* 临时调试日志开关: 0=关闭, 1=开启 (数值宏必须用 #if 判断) */
#ifndef POWER_ADC_LOG_EN
#define POWER_ADC_LOG_EN 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* PC4 / ADC1_IN14 驱动电流检测 (12bit, 软件触发轮询, 100 mV/A 单向)
 * 注意: PC4=ADC1_IN14 (IN15 是 PC5); motor_hw_init() 也会配置同一引脚,
 *       两处配置一致, 仅共享 ADC1 外设 */
void power_adc_init(void);

/* 主循环调用: 10ms 采样一次, 1s 输出一次日志 */
void power_adc_poll(void);

/* 立即读取一次, 返回驱动电流 (A) */
bool power_adc_read(float *amp_a);

/* 最近一次原始值 (0..4095, 16 次采样平均) */
uint32_t power_adc_last_raw(void);

#ifdef __cplusplus
}
#endif

#endif /* POWER_ADC_H */

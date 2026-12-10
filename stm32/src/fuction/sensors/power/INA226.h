#ifndef __INA226_H
#define __INA226_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * INA226 功率/电流监测 (STM32F4 HAL 硬件 I2C1: PB8=SCL, PB9=SDA, 器件地址 0x40)
 * 校准: R_SHUNT=0.1Ω, Current_LSB=0.05mA, CAL=0x03C5 (实测修正值)
 * 所有读取返回 bool: false = I2C 失败或未初始化, 输出参数不写入
 */

bool INA226_Init(void);

bool INA226_GetBusVoltage(float *volt_v);    /* 总线电压 V */
bool INA226_GetShuntVoltage(float *volt_v);  /* 分流电压 V (有符号) */
bool INA226_GetCurrent(float *cur_a);        /* 电流 A (有符号) */
bool INA226_GetPower(float *pwr_w);          /* 功率 W */

#ifdef __cplusplus
}
#endif

#endif /* __INA226_H */

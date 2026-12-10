/*
 * INA226 功率/电流监测 (移植版, STM32F4 HAL 硬件 I2C1)
 * - 原文件依赖不存在的 MyI2C (F1 标准库软件 I2C), 此处改为 HAL_I2C (I2C1: PB8=SCL, PB9=SDA)
 * - 保留原校准: R_SHUNT=0.1Ω, Current_LSB=0.05mA, CAL=0x03C5 (实测修正值)
 * - 接口改为有符号/浮点物理量 (原 uint32_t 会丢负电流与小数)
 */
#include "INA226.h"
#include <stddef.h>
#include "stm32f4xx_hal.h"

/* ── I2C 硬件: I2C1 PB8/PB9, 100kHz ── */
#define INA226_I2C          I2C1
#define INA226_I2C_CLK_EN() __HAL_RCC_I2C1_CLK_ENABLE()
#define INA226_SCL_PORT     GPIOB
#define INA226_SCL_PIN      GPIO_PIN_8
#define INA226_SDA_PORT     GPIOB
#define INA226_SDA_PIN      GPIO_PIN_9
#define INA226_I2C_ADDR     (0x40 << 1)   /* A0=A1=GND → 0x40, HAL 需左移 1 位 */

static I2C_HandleTypeDef s_hi2c;
static bool s_ina_ready = false;

/* ── 寄存器地址 ── */
#define INA226_Configuration   0x00
#define INA226_Shuntvoltage    0x01
#define INA226_Busvoltage      0x02
#define INA226_Power           0x03
#define INA226_Current         0x04
#define INA226_Calibration     0x05
#define INA226_ManufacturerID  0xFE

/* ── 配置字: 4 次平均 / 1.1ms 转换 / 连续检测 (与原版一致) ── */
#define INA226_CONFIG_VALUE  0x4527
/* ── 校准值: 实测修正 CAL=965 (0x03C5), 见原版注释 ── */
#define INA226_CAL_VALUE     0x03C5

/* ── LSB (与原版一致) ── */
#define INA226_SHUNT_LSB_V   2.5e-6f    /* 2.5 µV */
#define INA226_BUS_LSB_V     1.25e-3f   /* 1.25 mV */
#define INA226_CUR_LSB_A     5.0e-5f    /* 0.05 mA */
#define INA226_PWR_LSB_W     1.25e-3f   /* 1.25 mW */

static void ina226_i2c_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    INA226_I2C_CLK_EN();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpio.Pin   = INA226_SCL_PIN | INA226_SDA_PIN;
    gpio.Mode  = GPIO_MODE_AF_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF4_I2C1;
    HAL_GPIO_Init(GPIOB, &gpio);

    s_hi2c.Instance             = INA226_I2C;
    s_hi2c.Init.ClockSpeed      = 100000;
    s_hi2c.Init.DutyCycle       = I2C_DUTYCYCLE_2;
    s_hi2c.Init.OwnAddress1     = 0;
    s_hi2c.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
    s_hi2c.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    s_hi2c.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    s_hi2c.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(&s_hi2c) != HAL_OK)
        return;

    s_ina_ready = true;
}

static bool ina226_write_reg(uint8_t reg, uint16_t val)
{
    uint8_t buf[3] = { reg, (uint8_t)(val >> 8), (uint8_t)(val & 0xFF) };
    return HAL_I2C_Master_Transmit(&s_hi2c, INA226_I2C_ADDR, buf, 3, 100) == HAL_OK;
}

static bool ina226_read_reg(uint8_t reg, uint16_t *val)
{
    uint8_t buf[2];
    if (HAL_I2C_Master_Transmit(&s_hi2c, INA226_I2C_ADDR, &reg, 1, 100) != HAL_OK)
        return false;
    if (HAL_I2C_Master_Receive(&s_hi2c, INA226_I2C_ADDR, buf, 2, 100) != HAL_OK)
        return false;
    *val = ((uint16_t)buf[0] << 8) | buf[1];
    return true;
}

bool INA226_Init(void)
{
    uint16_t id = 0;

    ina226_i2c_init();
    if (!s_ina_ready)
        return false;

    /* 读 Manufacturer ID (应为 0x5449 = 'TI') 验证器件在线 */
    if (!ina226_read_reg(INA226_ManufacturerID, &id) || id != 0x5449)
    {
        s_ina_ready = false;
        return false;
    }

    ina226_write_reg(INA226_Configuration, INA226_CONFIG_VALUE);
    ina226_write_reg(INA226_Calibration,   INA226_CAL_VALUE);
    return true;
}

bool INA226_GetBusVoltage(float *volt_v)
{
    uint16_t raw;
    if (!s_ina_ready || volt_v == NULL || !ina226_read_reg(INA226_Busvoltage, &raw))
        return false;
    *volt_v = (float)raw * INA226_BUS_LSB_V;
    return true;
}

bool INA226_GetShuntVoltage(float *volt_v)
{
    uint16_t raw;
    if (!s_ina_ready || volt_v == NULL || !ina226_read_reg(INA226_Shuntvoltage, &raw))
        return false;
    *volt_v = (int16_t)raw * INA226_SHUNT_LSB_V;
    return true;
}

bool INA226_GetCurrent(float *cur_a)
{
    uint16_t raw;
    if (!s_ina_ready || cur_a == NULL || !ina226_read_reg(INA226_Current, &raw))
        return false;
    *cur_a = (int16_t)raw * INA226_CUR_LSB_A;
    return true;
}

bool INA226_GetPower(float *pwr_w)
{
    uint16_t raw;
    if (!s_ina_ready || pwr_w == NULL || !ina226_read_reg(INA226_Power, &raw))
        return false;
    *pwr_w = (float)raw * INA226_PWR_LSB_W;
    return true;
}










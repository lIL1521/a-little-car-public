#ifndef __LED_PWM_H
#define __LED_PWM_H

#include "stm32f4xx_hal.h"

// 引脚定义
#define LED0_PIN  GPIO_PIN_6
#define LED0_PORT GPIOA
#define LED1_PIN  GPIO_PIN_7
#define LED1_PORT GPIOA

// ID枚举
typedef enum {
    LED_ID_0 = 0,
    LED_ID_1 = 1
} LED_ID_t;

// 兼容宏
#define LOGIC_LED_D2 LED_ID_0
#define LOGIC_LED_D3 LED_ID_1

// C++ 兼容
#ifdef __cplusplus
extern "C" {
#endif

extern volatile uint8_t param;

void BSP_LED_Init(void);
void BSP_LED_SetState(LED_ID_t id, uint8_t state);

void triggerFastBlink(void);
void triggerSlowBlink(void);
void triggerDiagPulse(uint8_t pulse_count);
void led_setDisconnected(void);
void updateFastBlink(void);
void updateSlowBlink(void);
void led_blink1(void);
void led_blink(void);

#ifdef __cplusplus
}
#endif

#endif
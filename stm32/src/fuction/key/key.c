#include "key.h"

#define KEY_K0_PIN  GPIO_PIN_3
#define KEY_K0_PORT GPIOE

/**
 * 按键初始化（配置为输入，上拉或浮空）
 */
void keyInit() {
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    __HAL_RCC_GPIOE_CLK_ENABLE();  // KEY_K0_PORT为GPIOE，需使能GPIOE时钟
    
    GPIO_InitStruct.Pin = KEY_K0_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_PULLUP;  // 上拉，假设按键按下接地
    HAL_GPIO_Init(KEY_K0_PORT, &GPIO_InitStruct);
}

/**
 * 按键扫描（非阻塞，带消抖）
 * 在loop中周期性调用
 */
void keyScan() {
    static uint32_t lastKeyTime = 0;        // 上一次按键触发时间
    static uint8_t lastKeyState = 1;        // 上一次按键状态（1表示未按下）
    uint8_t currentState = HAL_GPIO_ReadPin(KEY_K0_PORT, KEY_K0_PIN);
    
    // 检测下降沿（按下）并消抖
    if (currentState == 0 && lastKeyState == 1 && (HAL_GetTick() - lastKeyTime > 50)) {
        lastKeyTime = HAL_GetTick();
        param = 1;
    }
    lastKeyState = currentState;
}
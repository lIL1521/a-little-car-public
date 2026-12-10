#include <Arduino.h>
#include "stm32f4xx_hal.h"
#include "system.h"
#include "swo.h"

// ===================== 子函数 =====================

/**
 * @brief  读取指定寄存器位，返回定时器时钟是否使能
 */
static bool isTimerClockEnabled(volatile uint32_t* reg, uint32_t bitMask) {
    return (*reg & bitMask) != 0;
}

/**
 * @brief  打印单个定时器的状态
 */
static void printOneTimer(const char* name, bool enabled) {
    Log.print(name);
    Log.print(" : ");
    Log.println(enabled ? "ENABLED" : "disabled");
}

/**
 * @brief  检查所有 APB1 总线上挂载的通用定时器，并输出状态
 */
static void checkAPB1Timers() {
    Log.println("--- APB1 Timers ---");
    uint32_t reg = RCC->APB1ENR;

    printOneTimer("TIM2",  isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM2EN));
    printOneTimer("TIM3",  isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM3EN));
    printOneTimer("TIM4",  isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM4EN));
    printOneTimer("TIM5",  isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM5EN));
    printOneTimer("TIM6",  isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM6EN));
    printOneTimer("TIM7",  isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM7EN));
    printOneTimer("TIM12", isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM12EN));
    printOneTimer("TIM13", isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM13EN));
    printOneTimer("TIM14", isTimerClockEnabled(&RCC->APB1ENR, RCC_APB1ENR_TIM14EN));
}

/**
 * @brief  检查所有 APB2 总线上挂载的通用定时器，并输出状态
 */
static void checkAPB2Timers() {
    Log.println("--- APB2 Timers ---");
    printOneTimer("TIM1",  isTimerClockEnabled(&RCC->APB2ENR, RCC_APB2ENR_TIM1EN));
    printOneTimer("TIM8",  isTimerClockEnabled(&RCC->APB2ENR, RCC_APB2ENR_TIM8EN));
    printOneTimer("TIM9",  isTimerClockEnabled(&RCC->APB2ENR, RCC_APB2ENR_TIM9EN));
    printOneTimer("TIM10", isTimerClockEnabled(&RCC->APB2ENR, RCC_APB2ENR_TIM10EN));
    printOneTimer("TIM11", isTimerClockEnabled(&RCC->APB2ENR, RCC_APB2ENR_TIM11EN));
}

// ===================== 主函数（大函数） =====================
/**
 * @brief  一键检测并打印所有通用定时器的时钟使能状态
 */
void checkAllTimerClocks() {
    Log.println("===== System Timer Clock Status =====");

    // 调用两个子函数分别检查两条总线
    checkAPB1Timers();
    checkAPB2Timers();

    Log.println("=====================================");
}

// ===================== 示例调用 =====================
// 如果你已经使用了 FreeRTOS，请直接在任务中调用：
//
// void vLedBlinkTask(void *pvParameters) {
//     while (1) {
//         checkAllTimerClocks();       // 大函数，内部包含多个子函数
//         vTaskDelay(pdMS_TO_TICKS(5000));
//         // ... 其他工作
//     }
// }
// 如果没有使用 FreeRTOS，可以直接在 loop() 中调用：
void loop_114514() {
    static uint32_t last = 0;
    if (millis() - last > 5000) {
        last = millis();
        checkAllTimerClocks();
    }
}
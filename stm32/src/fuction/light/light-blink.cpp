#include "led_pwm.h"
#include "Arduino.h"
#include "HardwareTimer.h"

extern "C" {
    #include "FreeRTOS.h"
    #include "task.h"
    #include "key.h"
    #include "stm32f4xx_hal_tim.h"
}

#include "swo.h"
// void led_blink()
// {
//     static uint32_t last_time = 0;
//     if (millis() - last_time > 1000)
//     {
//         last_time = millis();

//         // 翻转 LED1
//         static bool flag = false;
//         flag = !flag;
//         BSP_LED_SetState(LED_ID_1, flag);
//         Log.println("LED1 Toggle (CPU doing other things...)");
//     }
// }
// 全局变量（供 C/C++ 共同访问）
volatile uint8_t param = 0;
// 给枚举命名，避免类型冲突
enum BlinkMode {
    MODE_NORMAL,
    MODE_SLOW,     // 慢闪模式（呼吸包控制）
    MODE_FAST
};

// 使用具名枚举类型
static BlinkMode blinkMode = MODE_SLOW;

// 快速闪烁相关变量
static uint32_t fastBlinkStartTime = 0;   // 快速闪烁开始时刻
static uint32_t fastBlinkLastToggleTime = 0; // 上次LED翻转时刻
static bool fastBlinkState = false;       // 当前LED状态（快速闪烁时使用）
static uint8_t lastParamValue = 0;        // 记录上次参数值，用于检测"数值变化"
static BlinkMode prevBlinkMode = MODE_NORMAL; // 快闪触发前保存的模式，结束后恢复

// 慢闪相关变量
static uint32_t slowBlinkLastToggleTime = 0;
static bool slowBlinkState = false;

// 诊断脉冲相关变量（LED1，非PWM）
static uint8_t diagPendingPulseCount = 0;
static uint8_t diagWorkingPulseCount = 0;
static bool diagLedOn = false;
static uint32_t diagLastTick = 0;
static const bool TX_DIAG_PRIORITY_MODE = false;

// 常量定义
const uint32_t FAST_BLINK_INTERVAL = 100; // 快速闪烁间隔（100ms）
const uint32_t FAST_BLINK_DURATION = 3000; // 快速闪烁持续时间（3秒）
const uint32_t SLOW_BLINK_INTERVAL = 1000; // 慢闪间隔（1秒）
const uint32_t DIAG_PULSE_ON_MS = 60;
const uint32_t DIAG_PULSE_OFF_MS = 90;

void triggerDiagPulse(uint8_t pulse_count) {
    if (pulse_count == 0) {
        return;
    }
    if (pulse_count > 3) {
        pulse_count = 3;
    }

    uint8_t free_slots = (diagPendingPulseCount >= 9) ? 0 : (uint8_t)(9 - diagPendingPulseCount);
    if (pulse_count > free_slots) {
        pulse_count = free_slots;
    }
    diagPendingPulseCount += pulse_count;
}

static void updateDiagPulse(void) {
    uint32_t now = HAL_GetTick();

    if (diagWorkingPulseCount == 0) {
        if (diagPendingPulseCount == 0) {
            return;
        }
        diagWorkingPulseCount = diagPendingPulseCount;
        diagPendingPulseCount = 0;
        diagLedOn = false;
        diagLastTick = now;
    }

    if (!diagLedOn) {
        if ((now - diagLastTick) >= DIAG_PULSE_OFF_MS) {
            diagLedOn = true;
            diagLastTick = now;
            BSP_LED_SetState(LED_ID_1, 1);
        }
        return;
    }

    if ((now - diagLastTick) >= DIAG_PULSE_ON_MS) {
        diagLedOn = false;
        diagLastTick = now;
        BSP_LED_SetState(LED_ID_1, 0);
        if (diagWorkingPulseCount > 0) {
            diagWorkingPulseCount--;
        }
    }
}

void triggerFastBlink() {
    prevBlinkMode = blinkMode;           // 保存当前模式（慢闪/普通），快闪结束后恢复
    blinkMode = MODE_FAST;
    fastBlinkStartTime = HAL_GetTick();
    fastBlinkLastToggleTime = fastBlinkStartTime;
    fastBlinkState = true;               // 进入快速模式时先点亮，视觉反馈更明显
    BSP_LED_SetState(LED_ID_1, fastBlinkState);
    Log.println("Fast blink triggered directly");
}


void checkAndStartFastBlink() {
    uint8_t currentParam = param;
    bool valueChanged = (currentParam != lastParamValue);
    lastParamValue = currentParam;

    // 只有参数发生变化且非0时，才启动/重启快速闪烁
    if (!valueChanged || currentParam == 0) {
        return;
    }

    triggerFastBlink();
    Log.println("Fast blink started by param change");
}

void updateFastBlink() {
    if (blinkMode != MODE_FAST) return;  // 仅当处于快速模式时执行

    uint32_t now = HAL_GetTick();
    
    // 检查是否达到3秒持续时间
    if (now - fastBlinkStartTime >= FAST_BLINK_DURATION) {
        // 超时，恢复之前保存的模式（慢闪或普通），并清除参数
        blinkMode = prevBlinkMode;
        prevBlinkMode = MODE_NORMAL;
        param = 0;                       // 参数归0
        Log.println("Fast blink ended, restoring previous mode");
        return;
    }
    
    // 非阻塞式LED翻转，实现快速闪烁
    if (now - fastBlinkLastToggleTime >= FAST_BLINK_INTERVAL) {
        fastBlinkLastToggleTime = now;
        fastBlinkState = !fastBlinkState;
        BSP_LED_SetState(LED_ID_1, fastBlinkState);
    }
}

void triggerSlowBlink() {
    // 如果当前正在快闪，只记录快闪结束后恢复为慢闪
    if (blinkMode == MODE_FAST) {
        prevBlinkMode = MODE_SLOW;
        return;
    }
    blinkMode = MODE_SLOW;
    slowBlinkLastToggleTime = HAL_GetTick();
    slowBlinkState = false;
    BSP_LED_SetState(LED_ID_1, 0);
    Log.println("Slow blink triggered by breath packet");
}

void updateSlowBlink() {
    if (blinkMode != MODE_SLOW) return;

    uint32_t now = HAL_GetTick();
    if (now - slowBlinkLastToggleTime >= SLOW_BLINK_INTERVAL) {
        slowBlinkLastToggleTime = now;
        slowBlinkState = !slowBlinkState;
        BSP_LED_SetState(LED_ID_1, slowBlinkState);
    }
}

/**
  * @brief 断开连接时调用：停止慢闪，LED 熄灭等待重连
  */
void led_setDisconnected(void) {
    blinkMode = MODE_NORMAL;
    BSP_LED_SetState(LED_ID_1, 0);
}

void normalBlink() {
    if (blinkMode != MODE_NORMAL) return;

    // 保留原始普通闪烁逻辑，当前通过 while(0) 禁用，避免影响按键控制回归验证
    while (0) {
        static uint32_t last_time = 0;
        if (millis() - last_time > 1000) {
            last_time = millis();
            static bool flag = false;
            flag = !flag;
            BSP_LED_SetState(LED_ID_1, flag);
            Log.println("LED1 Toggle (CPU doing other things...)");
        }
    }
}
void led_blink1() {
    keyScan();
    updateDiagPulse();
    if (TX_DIAG_PRIORITY_MODE) return;
    checkAndStartFastBlink();
    updateFastBlink();
    updateSlowBlink();
    normalBlink();
}

static void vLedBlinkTask(void *pvParameters) {
    (void)pvParameters;
    while (1) {
        led_blink1();
        // 建议降低打印频率，10ms打印一次可能导致串口阻塞
        // Log.println("LED Blink Task Running...");                
        vTaskDelay(pdMS_TO_TICKS(10));   
    }
}

void led_blink() {
    // 非阻塞式调用：在 Arduino loop() 中定期调用，不启动 FreeRTOS 调度器
    // 改用 HAL_GetTick() 轮询，避免 FreeRTOS 和 Arduino SysTick 冲突导致死机
    static uint32_t lastBlinkTick = 0;
    uint32_t now = HAL_GetTick();
    
    if ((now - lastBlinkTick) >= 10) {  // 每 10ms 执行一次
        lastBlinkTick = now;
        led_blink1();
    }
}
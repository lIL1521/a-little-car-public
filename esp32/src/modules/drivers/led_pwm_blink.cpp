#include "./drivers.h"

// FreeRTOS 任务句柄
TaskHandle_t breathTaskHandle = nullptr;
static bool ledcReady = false;

// --- 核心任务函数 ---
void BreathTask(void * parameter) {
    Serial.printf("[BreathTask] Running on Core %d\n", xPortGetCoreID());

    if (!ledcReady) {
        Serial.println("[BreathTask] LEDC not initialized, task exit");
        vTaskDelete(nullptr);
        return;
    }

    int duty = 0;
    int step = 2; // 步进值，控制呼吸速度

    for (;;) {
        ledcWrite(LEDC_CH, duty);
        duty += step;
        if (duty <= 0 || duty >= 255) {
            step = -step;
        }

        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}

void startBreathTask() {
    if (breathTaskHandle != nullptr) {
        return;
    }

    // 先在主上下文初始化 LEDC，避免任务中初始化导致的不稳定。
    const uint32_t realFreq = ledcSetup(LEDC_CH, LEDC_FREQ, LEDC_RES);
    ledcAttachPin(LED_PIN, LEDC_CH);
    ledcReady = (realFreq > 0);

    if (!ledcReady) {
        Serial.println("[startBreathTask] LEDC init failed");
        return;
    }

    // 创建任务，绑定到 Core 0
    // 增大任务栈，避免串口输出和驱动调用造成栈压力。
    xTaskCreatePinnedToCore(
        BreathTask,      // 任务函数
        "BreathLED",     // 任务名称
        4096,            // 栈大小
        NULL,            // 参数
        1,               // 优先级
        &breathTaskHandle, 
        0                // 核心 ID: 0
    );
}
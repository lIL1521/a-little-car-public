/**
 * @file votlage_monitor.cpp
 * @brief 电池电压监测模块
 * 
 * 监测系统供电电压，当电压低于阈值时自动终止呼吸灯PWM任务，
 * 切换为 GPIO 快速闪烁报警模式。
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/adc.h"
#include "esp_adc_cal.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_task_wdt.h"
#include "drivers.h"          // 提供 LED_PIN 等定义

// ========== 配置参数 ==========
#define VOLTAGE_FAULT_THRESHOLD_MV   2000    // 电压低于2.0V触发
#define ADC_SAMPLE_COUNT             5       // 每次采样平均次数
#define FAULT_CONSECUTIVE_COUNT      3       // 连续3次低于阈值才触发
#define CHECK_INTERVAL_MS            200     // 检测间隔
#define ADC_RAW_VALID_MIN            50      // ADC原始值低于此值则判定引脚未连接，跳过检测

static esp_adc_cal_characteristics_t adc_chars;
static bool voltage_fault_occurred = false;

// 引用外部呼吸灯任务句柄（定义于 led_pwm_blink.cpp）
extern TaskHandle_t breathTaskHandle;

// ========== 电压异常处理（立刻终止呼吸灯，切换为快速闪烁）==========
static void voltage_fault_handler(void)
{
    if (voltage_fault_occurred) return;
    voltage_fault_occurred = true;

    Serial.printf("[VoltMonitor] ⚠ 电压过低! 触发故障处理\n");

    // 1. 直接结束呼吸灯PWM任务，不修改原始任务代码
    if (breathTaskHandle != nullptr) {
        vTaskDelete(breathTaskHandle);
        breathTaskHandle = nullptr;
        Serial.printf("[VoltMonitor] 呼吸灯任务已终止\n");
    }

    // 2. 重置LED引脚（断开LEDC外设），配置为纯GPIO输出
    gpio_reset_pin((gpio_num_t)LED_PIN);
    gpio_config_t led_conf = {};
    led_conf.mode = GPIO_MODE_OUTPUT;
    led_conf.pin_bit_mask = (1ULL << LED_PIN);
    gpio_config(&led_conf);

    // 3. 完全快速闪烁报警（持续100ms快速闪烁）
    // 注意：此处不使用 vTaskSuspendAll()，因为 vTaskDelay 需要调度器运行
    while (1) {
        gpio_set_level((gpio_num_t)LED_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
        gpio_set_level((gpio_num_t)LED_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_task_wdt_reset();
    }
}

// ========== 电压监测任务 ==========
static void check_voltage_task(void *pvParameters)
{
    // 初始化ADC（使用GPIO34 → ADC1_CHANNEL_6）
    adc1_config_width(ADC_WIDTH_BIT_12);
    adc1_config_channel_atten(ADC1_CHANNEL_6, ADC_ATTEN_DB_12);
    esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_12, ADC_WIDTH_BIT_12, 1100, &adc_chars);

    Serial.printf("[VoltMonitor] 启动监测 | ADC: ADC1_CHANNEL_6 (GPIO34) | 阈值: %dmV | 消抖: %d次\n",
                  VOLTAGE_FAULT_THRESHOLD_MV, FAULT_CONSECUTIVE_COUNT);
    Serial.printf("[VoltMonitor] 如需更换端口, 修改 adc1_config_channel_atten() 中的通道宏\n");
    Serial.printf("[VoltMonitor] 可用通道: ADC1_CHANNEL_0(GPIO36) _1(GPIO37) _2(GPIO38) _3(GPIO39) _4(GPIO32) _5(GPIO33) _6(GPIO34) _7(GPIO35)\n");

    int low_count = 0;
    unsigned long last_log_tick = 0;

    while (1) {
        // 多次采样取平均，同时检查ADC引脚是否已连接
        uint32_t sum = 0;
        uint32_t raw_sum = 0;
        bool pin_connected = true;

        for (int i = 0; i < ADC_SAMPLE_COUNT; i++) {
            int raw = adc1_get_raw(ADC1_CHANNEL_6);
            raw_sum += raw;
            sum += esp_adc_cal_raw_to_voltage(raw, &adc_chars);
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        uint32_t avg_raw = raw_sum / ADC_SAMPLE_COUNT;

        // 如果ADC原始平均值极低（引脚悬空/未连接），跳过检测以免误触发
        if (avg_raw < ADC_RAW_VALID_MIN) {
            pin_connected = false;
        }

        if (pin_connected) {
            uint32_t voltage_mv = sum / ADC_SAMPLE_COUNT;

            // 每 5 秒打印一次电压日志
            if (xTaskGetTickCount() - last_log_tick >= pdMS_TO_TICKS(5000)) {
                last_log_tick = xTaskGetTickCount();
                Serial.printf("[VoltMonitor] raw=%4d 电压=%dmV 低电计数=%d\n",
                              avg_raw, voltage_mv, low_count);
            }

            // 阈值判断（带消抖）
            if (voltage_mv < VOLTAGE_FAULT_THRESHOLD_MV) {
                low_count++;
                if (low_count >= FAULT_CONSECUTIVE_COUNT && !voltage_fault_occurred) {
                    Serial.printf("[VoltMonitor] 连续%d次低于阈值(%dmV)，触发故障!\n",
                                  FAULT_CONSECUTIVE_COUNT, VOLTAGE_FAULT_THRESHOLD_MV);
                    voltage_fault_handler();   // 该函数不会返回
                }
            } else {
                low_count = 0;
            }
        } else {
            // 引脚未连接时每 10 秒打印一次提示
            if (xTaskGetTickCount() - last_log_tick >= pdMS_TO_TICKS(10000)) {
                last_log_tick = xTaskGetTickCount();
                Serial.printf("[VoltMonitor] ⚡ ADC引脚未连接(raw=%d<%d)，跳过检测。请检查硬件或更换ADC通道\n",
                              avg_raw, ADC_RAW_VALID_MIN);
            }
            low_count = 0;   // 引脚未连接时复位计数，避免累积误触发
        }
        vTaskDelay(pdMS_TO_TICKS(CHECK_INTERVAL_MS));
    }
}

// ========== 启动电压监测任务（供 main.cpp 调用）==========
void startVoltageMonitor(void)
{
    xTaskCreatePinnedToCore(
        check_voltage_task,
        "volt_check",
        4096,
        NULL,
        10,         // 最高优先级
        NULL,
        0           // 绑定 Core 0
    );
}

#include "iphone_sensor.h"
#include "system.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_timer.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

// ── 日志标签 ──────────────────────────────────────────────────
static const char *TAG = "SensorPair";

// ── 3 分钟配对窗口（毫秒） ────────────────────────────────────
#define PAIR_WINDOW_MS  (3UL * 60UL * 1000UL)

// ── 任务配置 ──────────────────────────────────────────────────
#define PAIR_TASK_STACK_SIZE  3072
#define PAIR_TASK_PRIORITY    1
#define PAIR_TASK_NAME        "SensorPair"
#define PAIR_QUEUE_LEN        4

// ── 内部消息类型 ──────────────────────────────────────────────
typedef enum {
    MSG_CTW8,   // cTW8-ip-start
    MSG_CTW9,   // cTW9-{json}
} SensorPairMsgType_t;

typedef struct {
    SensorPairMsgType_t type;
    char    json[256];      // cTW9 JSON 副本
    size_t  json_len;       // cTW9 JSON 长度
} SensorPairMsg_t;

// ── 内部静态变量 ──────────────────────────────────────────────
static QueueHandle_t   s_pair_queue    = NULL;
static bool            s_ctw8_received = false;   // cTW8 是否已到达
static uint32_t        s_ctw8_tick_ms  = 0;        // cTW8 到达时的时间戳 (ms)

// ================================================================
//  内部：发送 cTW-received 回复
// ================================================================

static void send_received(void)
{
    extern void bluetooth_send_string(const char *text);
    bluetooth_send_string("cTW-received");
}

// ================================================================
//  后台任务（永久循环，等待队列消息）
// ================================================================

static void iphone_sensor_pair_task(void *pvParam)
{
    (void)pvParam;
    SensorPairMsg_t msg;

    Serial.printf("[%s] Task started.\n", TAG);

    while (1) {
        if (xQueueReceive(s_pair_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        switch (msg.type) {

        // ── cTW8：记录时间戳，激活窗口 ──
        case MSG_CTW8: {
            s_ctw8_received = true;
            s_ctw8_tick_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
            Serial.printf("[%s] cTW8: pairing window opened (3 min).\n", TAG);
            send_received();
            break;
        }

        // ── cTW9：校验窗口 → 解析 JSON → 写入 NVS ──
        case MSG_CTW9: {
            // 1. 校验 cTW8 是否已激活
            if (!s_ctw8_received) {
                Serial.printf("[%s] cTW9 rejected: cTW8 not received first.\n", TAG);
                break;
            }

            // 2. 校验 3 分钟窗口
            uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
            uint32_t elapsed = now_ms - s_ctw8_tick_ms;

            if (elapsed > PAIR_WINDOW_MS) {
                Serial.printf("[%s] cTW9 rejected: window expired (%lu ms > %lu ms).\n",
                              TAG, (unsigned long)elapsed, (unsigned long)PAIR_WINDOW_MS);
                s_ctw8_received = false;
                s_ctw8_tick_ms = 0;
                break;
            }

            // 3. 确保 JSON null-terminated
            size_t copy_len = (msg.json_len < sizeof(msg.json) - 1)
                              ? msg.json_len : sizeof(msg.json) - 1;
            msg.json[copy_len] = '\0';

            // 4. 解析 JSON
            JsonDocument doc;
            DeserializationError err = deserializeJson(doc, msg.json);
            if (err) {
                Serial.printf("[%s] cTW9 JSON parse error: %s\n", TAG, err.c_str());
                break;
            }

            const char *ip   = doc["ip"];
            uint16_t    port = (uint16_t)doc["port"].as<uint16_t>();
            if (port == 0) port = IPHONE_SENSOR_DEFAULT_PORT;

            if (!ip || strlen(ip) == 0) {
                Serial.printf("[%s] cTW9 rejected: missing 'ip' field.\n", TAG);
                break;
            }

            // 5. 更新配置并写入 NVS（iPhone 传感器）
            IPhoneSensorConfig_t cfg;
            iphone_sensor_get_config(&cfg);
            strlcpy(cfg.server_ip, ip, sizeof(cfg.server_ip));
            cfg.server_port = port;

            iphone_sensor_set_config(&cfg);
            iphone_sensor_save_config();

            Serial.printf("[%s] cTW9: sensor config saved: %s:%u (elapsed=%lu ms)\n",
                          TAG, cfg.server_ip, cfg.server_port, (unsigned long)elapsed);

            // 6. 同步保存到 mdns_access NVS（供 MdnsAccess 任务使用）
            pair_nvs_save_mdns_access(ip, port);

            // 7. 启动传感器 UDP 接收任务
            esp_err_t start_ret = iphone_sensor_start();
            if (start_ret == ESP_OK) {
                Serial.printf("[%s] iPhone sensor task started.\n", TAG);
            } else {
                Serial.printf("[%s] iPhone sensor start returned %s (already running?)\n",
                              TAG, esp_err_to_name(start_ret));
            }

            // 8. 回复 + 重置
            send_received();
            s_ctw8_received = false;
            s_ctw8_tick_ms = 0;
            break;
        }
        }
    }
}
static void iphone_sensor_pair_auto_init(void)
{
    static bool initDone = false;
    if (initDone) return;
    initDone = true;

    s_pair_queue = xQueueCreate(PAIR_QUEUE_LEN, sizeof(SensorPairMsg_t));
    if (s_pair_queue == NULL) {
        Serial.printf("[%s] Failed to create queue.\n", TAG);
        return;
    }

    BaseType_t ret = xTaskCreatePinnedToCore(
        iphone_sensor_pair_task,
        PAIR_TASK_NAME,
        PAIR_TASK_STACK_SIZE,
        NULL,
        PAIR_TASK_PRIORITY,
        NULL,
        1  // Core 1
    );

    if (ret != pdPASS) {
        Serial.printf("[%s] Failed to create task.\n", TAG);
        vQueueDelete(s_pair_queue);
        s_pair_queue = NULL;
        return;
    }

    Serial.printf("[%s] Init: queue + task created.\n", TAG);
}

void iphone_sensor_pair_handle_ctw8(void)
{
    iphone_sensor_pair_auto_init();
    if (s_pair_queue == NULL) return;

    SensorPairMsg_t msg;
    msg.type = MSG_CTW8;
    msg.json_len = 0;

    if (xQueueSend(s_pair_queue, &msg, pdMS_TO_TICKS(10)) != pdPASS) {
        Serial.printf("[%s] cTW8 queue full, dropped.\n", TAG);
    }
}

void iphone_sensor_pair_handle_ctw9(const char *json, size_t json_len)
{
    iphone_sensor_pair_auto_init();
    if (s_pair_queue == NULL) return;

    SensorPairMsg_t msg;
    msg.type = MSG_CTW9;
    msg.json_len = (json_len < sizeof(msg.json)) ? json_len : sizeof(msg.json) - 1;
    memcpy(msg.json, json, msg.json_len);
    msg.json[msg.json_len] = '\0';

    if (xQueueSend(s_pair_queue, &msg, pdMS_TO_TICKS(10)) != pdPASS) {
        Serial.printf("[%s] cTW9 queue full, dropped.\n", TAG);
    }
}

void iphone_sensor_pair_reset(void)
{
    s_ctw8_received = false;
    s_ctw8_tick_ms = 0;
}

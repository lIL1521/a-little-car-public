#include "iphone_sensor.h"
#include "system.h"
#include <Arduino.h>
#include <WiFiUdp.h>
#include <esp_timer.h>

// ── 日志标签 ──────────────────────────────────────────────────
static const char *TAG = "iPhoneSensor";

// ── 任务配置 ──────────────────────────────────────────────────
#define TASK_STACK_SIZE   3072
#define TASK_PRIORITY     1
#define TASK_NAME         "iPhoneSensor"
#define POLL_MS           50       // UDP 轮询间隔
#define STOP_WAIT_MS      1000     // 停止等待超时
#define UDP_BUF_SIZE      1472     // 以太网 MTU 内最大 UDP 载荷

// ── 全局变量 ──────────────────────────────────────────────────
IPhoneSensorConfig_t g_sensor_config = {0};

// ── 内部静态变量 ──────────────────────────────────────────────
static TaskHandle_t    s_task_handle    = NULL;
static volatile bool   s_stop_requested = false;
static bool            s_initialized    = false;
static WiFiUDP         s_udp;
static bool            s_udp_begun      = false;


static void iphone_sensor_task(void *pvParam)
{
    (void)pvParam;
    uint8_t buf[UDP_BUF_SIZE];

    Serial.printf("[%s] Task started, listening on port %u\n",
                  TAG, g_sensor_config.server_port);

    while (!s_stop_requested) {
        // 确保 UDP 已绑定
        if (!s_udp_begun) {
            if (strlen(g_sensor_config.server_ip) == 0) {
                vTaskDelay(pdMS_TO_TICKS(POLL_MS));
                continue;
            }
            if (s_udp.begin(g_sensor_config.server_port)) {
                s_udp_begun = true;
                Serial.printf("[%s] UDP listening on port %u\n",
                              TAG, g_sensor_config.server_port);
            } else {
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
            continue;
        }

        // 接收数据包
        int packetSize = s_udp.parsePacket();
        if (packetSize > 0) {
            int len = s_udp.read(buf, sizeof(buf));
            if (len > 0) {
                // 通过 SPI 转发原始数据到 STM32（iphone_sensor_share 内部限速 60Hz）
                iphone_sensor_share_feed(buf, (size_t)len);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }

    // ── 清理 ──
    if (s_udp_begun) {
        s_udp.stop();
        s_udp_begun = false;
    }
    s_task_handle = NULL;
    Serial.printf("[%s] Task exited.\n", TAG);
    vTaskDelete(NULL);
}

// ================================================================
//  公开 API
// ================================================================

void iphone_sensor_init(void)
{
    if (s_initialized) return;

    g_sensor_config.server_port = IPHONE_SENSOR_MDNS_PORT;
    iphone_sensor_load_config();

    // NVS 无记录 → 直接写入硬编码域名（不做 IP 解析）
    if (strlen(g_sensor_config.server_ip) == 0) {
        strlcpy(g_sensor_config.server_ip, IPHONE_SENSOR_MDNS_HOST,
                sizeof(g_sensor_config.server_ip));
        iphone_sensor_save_config();
        Serial.printf("[%s] Saved mDNS host to NVS: %s\n",
                      TAG, g_sensor_config.server_ip);
    }

    s_initialized = true;
    Serial.printf("[%s] Init: %s:%u\n",
                  TAG, g_sensor_config.server_ip, g_sensor_config.server_port);
}

esp_err_t iphone_sensor_start(void)
{
    if (!s_initialized) iphone_sensor_init();
    if (s_task_handle != NULL) return ESP_FAIL;

    s_stop_requested = false;

    BaseType_t ret = xTaskCreate(
        iphone_sensor_task, TASK_NAME, TASK_STACK_SIZE,
        NULL, TASK_PRIORITY, &s_task_handle
    );

    if (ret == pdPASS) {
        Serial.printf("[%s] Task created.\n", TAG);
        return ESP_OK;
    }
    s_task_handle = NULL;
    return ESP_FAIL;
}

void iphone_sensor_stop(void)
{
    if (s_task_handle == NULL) return;

    s_stop_requested = true;
    TickType_t timeout = pdMS_TO_TICKS(STOP_WAIT_MS);
    while (s_task_handle != NULL && timeout > 0) {
        vTaskDelay(pdMS_TO_TICKS(10));
        timeout -= pdMS_TO_TICKS(10);
    }
    if (s_task_handle != NULL) {
        vTaskDelete(s_task_handle);
        s_task_handle = NULL;
    }
    s_udp_begun = false;
    Serial.printf("[%s] Stopped.\n", TAG);
}


void iphone_sensor_save_config(void)
{
    pair_nvs_save_sensor(g_sensor_config.server_ip, g_sensor_config.server_port);
}

void iphone_sensor_load_config(void)
{
    pair_nvs_load_sensor(g_sensor_config.server_ip,
                          sizeof(g_sensor_config.server_ip),
                          &g_sensor_config.server_port);
    Serial.printf("[%s] Loaded: %s:%u\n",
                  TAG, g_sensor_config.server_ip, g_sensor_config.server_port);
}

void iphone_sensor_get_config(IPhoneSensorConfig_t *out)
{
    if (out) memcpy(out, &g_sensor_config, sizeof(IPhoneSensorConfig_t));
}

void iphone_sensor_set_config(const IPhoneSensorConfig_t *cfg)
{
    if (cfg) memcpy(&g_sensor_config, cfg, sizeof(IPhoneSensorConfig_t));
}

bool iphone_sensor_is_running(void)
{
    return (s_task_handle != NULL);
}

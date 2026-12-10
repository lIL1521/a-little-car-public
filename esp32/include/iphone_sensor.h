#ifndef IPHONE_SENSOR_H
#define IPHONE_SENSOR_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * iPhone 局域网传感器模块（精简版）
 *
 * 功能：
 *   通过 UDP 接收 iPhone SensorStream 服务的数据包，
 *   服务器 IP 与端口通过 NVS 持久化存储。
 *
 * 依赖：
 *   - FreeRTOS (任务创建)
 *   - Preferences (ESP32 Arduino NVS 封装)
 *   - WiFiUDP (Arduino 内置 UDP 栈)
 *
 * 启动方式：调用 iphone_sensor_start() 创建独立任务，
 *           不集成到 main.cpp 的主循环中。
 * ================================================================ */

// ── NVS ───────────────────────────────────────────────────────
#define NVS_NS_IPHONE_SENSOR  "iphone_sensor"
#define NVS_KEY_SERVER_IP     "server_ip"      // 字符串: iPhone IP 地址
#define NVS_KEY_SERVER_PORT   "server_port"    // uint16_t: 端口号

#define IPHONE_SENSOR_DEFAULT_PORT  5678
#define IPHONE_SENSOR_MAX_IP_LEN    64

// ── mDNS 硬编码（无需 BLE 配对即可自动发现） ─────────────────
#define IPHONE_SENSOR_MDNS_HOST    "yangguangdeiPhone.local"
#define IPHONE_SENSOR_MDNS_PORT    5678
#define IPHONE_SENSOR_MDNS_TIMEOUT 5000   // mDNS 查询超时 (ms)

// ── 配置结构（仅 IP + 端口） ──────────────────────────────────
typedef struct {
    char     server_ip[IPHONE_SENSOR_MAX_IP_LEN];
    uint16_t server_port;
} IPhoneSensorConfig_t;

// ── 公开 API ──────────────────────────────────────────────────

void iphone_sensor_init(void);

/**
 * @brief 启动 UDP 接收任务
 * @return ESP_OK / ESP_FAIL
 */
esp_err_t iphone_sensor_start(void);

/**
 * @brief 停止接收任务
 */
void iphone_sensor_stop(void);

void iphone_sensor_save_config(void);
void iphone_sensor_load_config(void);
void iphone_sensor_get_config(IPhoneSensorConfig_t *out);
void iphone_sensor_set_config(const IPhoneSensorConfig_t *cfg);
bool iphone_sensor_is_running(void);

extern IPhoneSensorConfig_t g_sensor_config;

/**
 * @brief 处理 cTW8 指令："cTW8-ip-start"
 */
void iphone_sensor_pair_handle_ctw8(void);

/**
 * @brief 处理 cTW9 指令："cTW9-{json}"
 * @param json      JSON 字符串指针
 * @param json_len  JSON 长度
 */
void iphone_sensor_pair_handle_ctw9(const char *json, size_t json_len);

/**
 * @brief 重置配对状态（清除 cTW8 标记和计时器）
 */
void iphone_sensor_pair_reset(void);

/**
 * @brief 接收 iPhone 传感器原始数据，通过 SPI 转发到 STM32
 *
 * 当前为原始透传（[SR] + raw_data），后续将拆分为 IMU/GPS 独立通道。
 * 内部调用 hspi_send_raw()，受 60Hz 速率限制。
 *
 * @param data  UDP 接收到的原始数据
 * @param len   数据长度
 */
void iphone_sensor_share_feed(const uint8_t *data, size_t len);
#ifndef SENSOR_SHARE_DEBUG
#define SENSOR_SHARE_DEBUG 0  // 调试打印开关，1=启用，0=禁用
#endif

#ifdef __cplusplus
}
#endif

#endif // IPHONE_SENSOR_H
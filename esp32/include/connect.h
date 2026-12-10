#ifndef CONNECT_H
#define CONNECT_H

#include <Arduino.h>
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "esp_netif.h"
#include "esp_event.h"
#include <WiFi.h>

#define AP_SSID "ESP32_AP"
#define AP_PASSWORD "12345678fbbbvssp"

void native_wifi_ap_init();
// void ap_setup(const char* ssid, const char* password);

//part-1 wifi-ap模式

extern char ssid[32];
extern char password[64];

void wifi_connect(const char* ssid, const char* password);
void wifi_monitor();
void wifi_service();
void wifi_restart();
void wifi_setup();

// --- 新 WiFi 连接逻辑 (wifi_connect_1.cpp, 事件驱动) ---
void wifi1_set_credentials(const char *ssid, const char *password);
void wifi1_connect(void);
void wifi1_disconnect(void);
void wifi1_force_off(void);
void wifi1_wake(void);
void wifi1_restart(void);
int  wifi1_get_network_status(void);
void wifi1_setup(void);

extern int g_networkStatus;

extern volatile bool wifi_forced_off;
extern volatile bool connect_requested;
extern volatile bool ever_connected;
extern volatile bool off_logged;

//part-2 wifi连接

#include <NimBLEDevice.h>

void bluetooth_setup();
bool bluetooth_is_connected();
bool bluetooth_is_ready();

//part-3 蓝牙处理

void processReceivedData1(const uint8_t *data, size_t len);

//part4-配网解析
bool pair_parse_wifi_json(const char *json, char *out_ssid, size_t ssid_size,
                          char *out_pass, size_t pass_size);
void pair_parse_async(const char *json);

extern char g_serverName[64];
extern uint16_t g_serverPort;

// MQTT 凭证（cTW5 成功获取后写入）
extern char g_mqtt_client_id[32];
extern char g_mqtt_password[64];
extern char g_mqtt_broker[64];

void bluetooth_send_string(const char *text);

//part5-蓝牙逻辑验证
void pair_send_to_server_async(const char *payload);

//part6-网络操作任务句柄（用于 cTW5/cTW7 互斥）
extern TaskHandle_t g_netTaskHandle;
extern volatile bool g_netTaskSuperseded;  /* 新任务到达时置 true，旧任务检测后自行退出 */
void pair_reset_state(void);

//part7-cTW7 直连 WiFi 修复
void pair_repair_cTW7(const char *json);

//part8-MQTT 指令解析与分发（基于 ESP-MQTT 独立客户端）
void mqtt_cmd_init(void);           // 初始化并启动 MQTT 客户端（自动重连）
void mqtt_cmd_disconnect(void);     // 断开清理
void mqtt_cmd_reinit(void);         // 热重启：断开后重新初始化（凭证变更时使用）
bool mqtt_cmd_is_initialized(void); // 查询是否已初始化（供外部模块检查）

// MQTT 传感器数据上报：入队原始 iPhone 传感器包(84B)，由 core1 任务解析并 JSON 发布
void mqtt_sensor_feed(const uint8_t *data, size_t len);

//part10-mDNS 服务
void ser_mdns_init(void);
void mdns_gr_init(void);

//part9-日志脱敏工具
// 安全打印 JSON：将 password 值替换为 ***，避免密码泄露
static inline void log_json_safe(const char *tag, const char *json) {
    const char *key = strstr(json, "\"password\":\"");
    if (key) {
        const char *val = key + 12; // skip '"password":"'
        const char *end = strchr(val, '"');
        if (end) {
            Serial.printf("%s %.*s***%s\n", tag, (int)(val - json), json, end);
            return;
        }
    }
    Serial.printf("%s %s\n", tag, json);
}

void pair_nvs_load_mdns_access(char *host, size_t host_size, uint16_t *port);

#endif
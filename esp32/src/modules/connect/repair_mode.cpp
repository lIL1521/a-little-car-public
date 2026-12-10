#include "connect.h"
#include "system.h"
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_mac.h>
#include <PubSubClient.h>

/* ---------- cTW7 直连 WiFi 任务 ---------- */
static void repair_cTW7_task(void *pvParameters)
{
    // ★ 任务自身注册句柄，清除旧任务的超驰标记
    g_netTaskHandle = xTaskGetCurrentTaskHandle();
    g_netTaskSuperseded = false;

    char *json = (char *)pvParameters;
    if (!json) {
        if (g_netTaskHandle == xTaskGetCurrentTaskHandle()) {
            g_netTaskHandle = NULL;
        }
        vTaskDelete(NULL);
        return;
    }

    log_json_safe("[cTW7] Direct WiFi connect:", json);

    // ---- 1. 解析 WiFi 凭证 ----
    char tmp_ssid[32] = {0};
    char tmp_pass[64] = {0};

    if (!pair_parse_wifi_json(json, tmp_ssid, sizeof(tmp_ssid),
                              tmp_pass, sizeof(tmp_pass))) {
        Serial.println("[cTW7] Failed to parse WiFi JSON");
        free(json);
        if (g_netTaskHandle == xTaskGetCurrentTaskHandle()) {
            g_netTaskHandle = NULL;
        }
        vTaskDelete(NULL);
        return;
    }

    // ---- 2. 检查 WiFi 是否已连接且凭证一致（一致则跳过重连） ----
    bool creds_match = (strcmp(ssid, tmp_ssid) == 0 && strcmp(password, tmp_pass) == 0);
    bool wifi_ok = (WiFi.status() == WL_CONNECTED);

    if (creds_match && wifi_ok) {
        Serial.printf("[cTW7] WiFi already connected, skip reconnect.\n");
        // 仍更新全局变量（确保一致）
        strlcpy(ssid, tmp_ssid, sizeof(ssid));
        strlcpy(password, tmp_pass, sizeof(password));
        pair_wifi_nvs_save();
        notifyNetworkUp();  // 触发 NTP 同步（如尚未同步）
        goto ctw7_done;
    }

    // ---- 3. 保存到全局变量并连接 WiFi ----
    strlcpy(ssid, tmp_ssid, sizeof(ssid));
    strlcpy(password, tmp_pass, sizeof(password));
    pair_wifi_nvs_save();
    Serial.printf("[cTW7] WiFi credentials saved: SSID=\"%s\"\n", ssid);

    // ★ 阻止 wifiTask 后台干扰（避免 wifi_connect 超时后关 WiFi 射频）
    wifi_forced_off = true;
    connect_requested = false;

    // ★ 必须先关闭 UDP，再关闭 WiFi 射频，否则 lwIP 销毁后 udp.stop() 操作悬空指针
    ntp_stop_udp();

    WiFi.disconnect(true);
    vTaskDelay(pdMS_TO_TICKS(200));
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    Serial.printf("[cTW7] Connecting to WiFi: SSID=\"%s\" ...\n", ssid);

    // ---- 4. 等待连接（最长 15 秒） ----
    {
        int retry = 0;
        const int maxRetry = 150;  // 150 * 100ms = 15s
        while (WiFi.status() != WL_CONNECTED && retry < maxRetry) {
            /* 检测是否被新任务超驰 */
            if (g_netTaskSuperseded) {
                Serial.println("[cTW7] WiFi connect aborted (superseded).");
                wifi_forced_off = false;
                free(json);
                if (g_netTaskHandle == xTaskGetCurrentTaskHandle()) {
                    g_netTaskHandle = NULL;
                }
                vTaskDelete(NULL);
                return;
            }

            vTaskDelay(pdMS_TO_TICKS(100));
            retry++;
            if (retry % 50 == 0) {
                Serial.printf("[cTW7] Still connecting... (%d/%ds)\n",
                              retry / 10, maxRetry / 10);
            }
        }
    }

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[cTW7] WiFi connection failed");
        bluetooth_send_string("cTW-failed");
        wifi_forced_off = false;  // 恢复 wifiTask
        free(json);
        if (g_netTaskHandle == xTaskGetCurrentTaskHandle()) {
            g_netTaskHandle = NULL;
        }
        vTaskDelete(NULL);
        return;
    }
    Serial.printf("[cTW7] WiFi connected! IP: %s\n",
                  WiFi.localIP().toString().c_str());

    // ★ WiFi 重连成功后强制 NTP 重新同步时间
    notifyNetworkUp();

ctw7_done:
    // ---- 5. 返回 cTW-received（第1步完成） ----
    bluetooth_send_string("cTW-received");

    // ---- 6. MQTT 指令监听启动 ----
    // 如果 MQTT 监听已在运行（例如被 cTW5 启动），跳过临时测试和重复初始化
    if (mqtt_cmd_is_initialized()) {
        Serial.println("[cTW7] MQTT listener already active, skip.");
    } else if (g_mqtt_client_id[0] != '\0' && g_mqtt_password[0] != '\0') {
        // 有凭证但监听未启动 → 发布上线状态并初始化监听
        // 从 broker 解析主机和端口
        char mqttHost[64] = {0};
        uint16_t mqttPort = 1883;
        if (g_mqtt_broker[0] != '\0') {
            const char *p = g_mqtt_broker;
            if (strncmp(p, "mqtt://", 7) == 0) p += 7;
            const char *colon = strchr(p, ':');
            if (colon) {
                size_t hostLen = colon - p;
                if (hostLen >= sizeof(mqttHost)) hostLen = sizeof(mqttHost) - 1;
                memcpy(mqttHost, p, hostLen);
                mqttHost[hostLen] = '\0';
                mqttPort = (uint16_t)atoi(colon + 1);
            } else {
                strlcpy(mqttHost, p, sizeof(mqttHost));
            }
            /* localhost / 127.0.0.1 均不可达 → 替换为配网服务器地址 */
            if (strcmp(mqttHost, "localhost") == 0 || strcmp(mqttHost, "127.0.0.1") == 0) {
                strlcpy(mqttHost, g_serverName, sizeof(mqttHost));
            }
        } else {
            strlcpy(mqttHost, g_serverName, sizeof(mqttHost));
        }

        // 空配置保护
        if (mqttHost[0] == '\0') {
            Serial.println("[cTW7] No broker/server configured, skip MQTT.");
            goto ctw7_cleanup;
        }

        // 获取 BLE MAC 用于 topic
        char bleMac[18] = {0};
        {
            uint8_t mac[6];
            esp_read_mac(mac, ESP_MAC_BT);
            snprintf(bleMac, sizeof(bleMac), "%02X:%02X:%02X:%02X:%02X:%02X",
                     mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        }

        // ★ 检查是否已被新任务取代
        if (g_netTaskHandle != xTaskGetCurrentTaskHandle()) {
            Serial.println("[cTW7] Superseded by newer task, skip MQTT init");
            goto ctw7_cleanup;
        }

        // 发布上线状态（临时连接）
        {
            WiFiClient mqttWiFiClient;
            PubSubClient mqttClient(mqttWiFiClient);
            mqttClient.setServer(mqttHost, mqttPort);
            mqttClient.setKeepAlive(10);

            Serial.printf("[cTW7] MQTT publish status: connecting to %s:%u ...\n",
                          mqttHost, mqttPort);

            if (mqttClient.connect(g_mqtt_client_id, "", g_mqtt_password)) {
                Serial.printf("[cTW7] MQTT connected, publishing status...\n");
                char topic[64];
                snprintf(topic, sizeof(topic), "esp32/%s/status", bleMac);
                mqttClient.publish(topic, "{\"status\":\"online\"}", true);
                mqttClient.disconnect();
            } else {
                Serial.printf("[cTW7] MQTT connect failed, rc=%d\n",
                              mqttClient.state());
            }
            mqttWiFiClient.stop();
        }

        // 启动保活监听（独立模式）
        Serial.println("[cTW7] Starting MQTT command listener...");
        mqtt_cmd_init();
    } else {
        Serial.println("[cTW7] No MQTT credentials, skip MQTT init.");
    }

    // ---- 清理 ----
ctw7_cleanup:
    wifi_forced_off = false;  // 恢复 wifiTask 正常监控
    free(json);
    if (g_netTaskHandle == xTaskGetCurrentTaskHandle()) {
        g_netTaskHandle = NULL;
    }
    vTaskDelete(NULL);
}

/* ---------- cTW7 入口：被 bluetooth_se_do.cpp 调用 ---------- */
void pair_repair_cTW7(const char *json)
{
    // ★ 标记之前正在运行的任务为已过时（不强制删除，让它自然退出，避免网络栈状态损坏）
    if (g_netTaskHandle != NULL) {
        Serial.println("[cTW7] Previous task superseded");
        g_netTaskSuperseded = true;  /* 通知旧任务自行中止 */
        g_netTaskHandle = NULL;
    }

    // ★ 释放旧 MQTT 客户端（内部任务+缓冲区+TLS 资源），腾出内存给新任务
    mqtt_cmd_disconnect();

    // 重置 cTW5 配网状态机，清除内存中的临时凭证
    pair_reset_state();

    char *buf = (char *)malloc(256);
    if (!buf) return;
    strlcpy(buf, json, 256);

    // ★ 不传 &g_netTaskHandle，由任务自身在入口设置句柄，避免 xTaskCreatePinnedToCore 写入竞态
    if (xTaskCreatePinnedToCore(
            repair_cTW7_task,
            "cTW7_Task",
            3072,
            buf,
            1,
            NULL,   // 由任务自身 g_netTaskHandle = xTaskGetCurrentTaskHandle()
            1) != pdPASS)
    {
        Serial.println("[cTW7] Failed to create task, trying inline fallback...");
        free(buf);

        // ★ 兜底：任务创建失败时，直接在当前上下文执行修复逻辑
        // 从 json 中提取 WiFi 凭证（栈上处理，不创建新任务）
        char tmp_ssid[32] = {0};
        char tmp_pass[64] = {0};
        if (pair_parse_wifi_json(json, tmp_ssid, sizeof(tmp_ssid),
                                  tmp_pass, sizeof(tmp_pass))) {
            strlcpy(ssid, tmp_ssid, sizeof(ssid));
            strlcpy(password, tmp_pass, sizeof(password));
            pair_wifi_nvs_save();
            Serial.printf("[cTW7] [fallback] WiFi credentials saved: SSID=\"%s\"\n", ssid);

            wifi_forced_off = true;
            connect_requested = false;
            ntp_stop_udp();
            WiFi.disconnect(true);
            vTaskDelay(pdMS_TO_TICKS(200));
            WiFi.mode(WIFI_STA);
            WiFi.begin(ssid, password);

            // 不阻塞等待，让 wifiTask 后台接管连接
            wifi_forced_off = false;
            connect_requested = true;

            bluetooth_send_string("cTW-received");
            Serial.println("[cTW7] [fallback] WiFi credentials updated, handing off to wifiTask.");
        }
    }
}

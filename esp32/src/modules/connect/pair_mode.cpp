#include "connect.h"
#include "system.h"
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <esp_mac.h>
#include <PubSubClient.h>

/* ---------- 服务器信息存储（供外部调用） ---------- */
char g_serverName[64] = {0};
uint16_t g_serverPort = 0;

/* ---------- MQTT 凭证（cTW5 成功获取后写入） ---------- */
char g_mqtt_client_id[32] = {0};
char g_mqtt_password[64] = {0};
char g_mqtt_broker[64] = {0};

/* ---------- 网络操作任务句柄（cTW5 / cTW7 互斥） ---------- */
TaskHandle_t g_netTaskHandle = NULL;
volatile bool g_netTaskSuperseded = false;  /* 新任务到达时置 true，旧任务检测后自行退出 */

/* ---------- 首次 cTW5 中收到的凭证（供二次验证使用） ---------- */
static char g_stored_username[64] = {0};
static char g_stored_otp[64] = {0};

/* ========== 配网状态机 ========== */
typedef enum {
    PAIR_IDLE,           /* 空闲，等待 WiFi 配网（第1步） */
    PAIR_WIFI_DONE,      /* WiFi 已配，等待服务器信息（第2步，2分钟超时） */
} pair_state_t;

static pair_state_t g_pairState = PAIR_IDLE;
static unsigned long g_step1Time = 0;
static const unsigned long STEP2_TIMEOUT_MS = 120000;
static uint8_t g_step2Retries = 0;
#define STEP2_MAX_RETRIES 3

/* --- 配网状态处理函数 --- */
static pair_state_t pair_handle_idle(const char *buf);
static pair_state_t pair_handle_wifi_done(const char *buf);

/* ========== cTW5 凭证交换状态机 ========== */
typedef enum {
    CTW5_PARSE,          /* 解析 payload */
    CTW5_WIFI_CHECK,     /* 检查 WiFi 连通性 */
    CTW5_VERIFY_MQTT,    /* 二次验证模式：MQTT 直测 */
    CTW5_CRED_HTTP,      /* 凭证模式：HTTP POST */
    CTW5_CRED_RESP,      /* 凭证模式：解析 HTTP 响应 */
    CTW5_CRED_MQTT,      /* 凭证模式：MQTT 连通性测试 */
    CTW5_DONE,           /* 完成（发送 BLE 回复） */
    CTW5_ERROR,          /* 错误终止 */
} ctw5_state_t;

typedef struct {
    char username[64];
    char otp[64];
    char mqttSvr[64];
    int  mqttPort;
    bool isVerifyMode;
    char bleMac[18];
    int  httpStatus;
    String rawBuf;
    String body;
    bool success;
} Ctw5Context;

/* --- cTW5 状态处理函数 --- */
static ctw5_state_t ctw5_handle_parse(Ctw5Context *ctx, const char *data);
static ctw5_state_t ctw5_handle_wifi_check(Ctw5Context *ctx);
static ctw5_state_t ctw5_handle_verify_mqtt(Ctw5Context *ctx);
static ctw5_state_t ctw5_handle_cred_http(Ctw5Context *ctx);
static ctw5_state_t ctw5_handle_cred_resp(Ctw5Context *ctx);
static ctw5_state_t ctw5_handle_cred_mqtt(Ctw5Context *ctx);
static ctw5_state_t ctw5_handle_done(Ctw5Context *ctx);

/* ---------- 重置 cTW5 配网状态（cTW7 覆盖时调用） ---------- */
void pair_reset_state(void)
{
    g_pairState = PAIR_IDLE;
    g_step1Time = 0;
    g_step2Retries = 0;
    g_stored_username[0] = '\0';
    g_stored_otp[0] = '\0';
    // 不清除 g_mqtt_xxx / g_serverName，保留 NVS 已有凭证
    Serial.println("[Pair] State reset (by cTW7 override)");
}

/* ---------- 异步配网任务（核心 1） ---------- */
static QueueHandle_t g_pairQueue = NULL;

/* --- 状态处理：PAIR_IDLE（尝试解析 WiFi 配网） --- */
static pair_state_t pair_handle_idle(const char *buf)
{
    char tmp_ssid[32], tmp_pass[64];
    if (!pair_parse_wifi_json(buf, tmp_ssid, sizeof(tmp_ssid), tmp_pass, sizeof(tmp_pass))) {
        // 非 WiFi 消息：可能是重复下发的服务器信息（cTW4 servername/port）
        JsonDocument doc;
        if (!deserializeJson(doc, buf)) {
            const char *sn = doc["servername"];
            uint16_t port = doc["port"] | 0;
            if (sn && sn[0] && port > 0 &&
                strcmp(sn, g_serverName) == 0 && port == g_serverPort) {
                Serial.println("[Pair] Duplicate server info, reply cTW-received");
                bluetooth_send_string("cTW-received");
            }
        }
        return PAIR_IDLE;  // 不是 WiFi 消息，保持空闲
    }

    bool creds_match = (strcmp(ssid, tmp_ssid) == 0 && strcmp(password, tmp_pass) == 0);
    bool wifi_ok = (WiFi.status() == WL_CONNECTED);
    bool time_ok = isTimeSynced();

    strlcpy(ssid, tmp_ssid, sizeof(ssid));
    strlcpy(password, tmp_pass, sizeof(password));
    pair_wifi_nvs_save();

    if (!(creds_match && wifi_ok && time_ok)) {
        wifi1_restart();
    } else {
        Serial.println("[Pair] WiFi already connected & time synced, skip reconnect.");
    }

    g_step1Time = millis();
    g_step2Retries = 0;
    Serial.println("[Pair] Step 1 done, waiting for step 2...");
    return PAIR_WIFI_DONE;
}

/* --- 状态处理：PAIR_WIFI_DONE（等待第2步服务器信息） --- */
static pair_state_t pair_handle_wifi_done(const char *buf)
{
    unsigned long now = millis();
    if (now - g_step1Time > STEP2_TIMEOUT_MS) {
        Serial.println("[Pair] Step 2 timeout (>2min), reset");
        g_step2Retries = 0;
        return PAIR_IDLE;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, buf);
    if (err) {
        Serial.println("[Pair] Step 2 - JSON parse error");
        if (++g_step2Retries >= STEP2_MAX_RETRIES) {
            Serial.println("[Pair] Step 2 - Max retries reached, reset");
            g_step2Retries = 0;
            return PAIR_IDLE;
        }
        return PAIR_WIFI_DONE;
    }

    const char *sn = doc["servername"];
    uint16_t port = doc["port"] | 0;
    if (sn && sn[0] && port > 0) {
        strlcpy(g_serverName, sn, sizeof(g_serverName));
        g_serverPort = port;
        Serial.printf("[Pair] Step 2 - Server saved: %s:%d\n", g_serverName, g_serverPort);
        bluetooth_send_string("cTW-received");
        g_step2Retries = 0;
        return PAIR_IDLE;
    }

    Serial.println("[Pair] Step 2 - Invalid server info");
    if (++g_step2Retries >= STEP2_MAX_RETRIES) {
        Serial.println("[Pair] Step 2 - Max retries reached, reset");
        g_step2Retries = 0;
        return PAIR_IDLE;
    }
    return PAIR_WIFI_DONE;
}

void pair_parse_async(const char *json)
{
    static bool initDone = false;
    if (!initDone) {
        initDone = true;
        g_pairQueue = xQueueCreate(4, sizeof(char *));
        if (g_pairQueue) {
            xTaskCreatePinnedToCore(
                [](void *) {
                    while (1) {
                        char *buf = NULL;
                        if (xQueueReceive(g_pairQueue, &buf, portMAX_DELAY) != pdTRUE) continue;
                        if (!buf) continue;

                        switch (g_pairState) {
                            case PAIR_IDLE:
                                g_pairState = pair_handle_idle(buf);
                                break;
                            case PAIR_WIFI_DONE:
                                g_pairState = pair_handle_wifi_done(buf);
                                break;
                            default:
                                Serial.println("[Pair] Unknown state, reset to IDLE");
                                g_pairState = PAIR_IDLE;
                                break;
                        }
                        free(buf);
                    }
                },
                "PairTask", 4096, NULL, 1, NULL, 1);
        }
    }
    if (!g_pairQueue) return;

    char *buf = (char *)malloc(256);
    if (!buf) return;
    strlcpy(buf, json, 256);
    if (xQueueSend(g_pairQueue, &buf, 0) != pdTRUE) {
        free(buf);
    }
}

/* ---------- 同步 WiFi 解析（供任务内部调用） ---------- */
bool pair_parse_wifi_json(const char *json, char *out_ssid, size_t ssid_size,
                          char *out_pass, size_t pass_size)
{
    // 容错：将 '=' 替换为 ':'，兼容 Android 端非标格式
    char norm[256];
    size_t n = strlen(json);
    if (n >= sizeof(norm)) n = sizeof(norm) - 1;
    for (size_t i = 0; i < n; i++) {
        norm[i] = (json[i] == '=') ? ':' : json[i];
    }
    norm[n] = '\0';

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, norm);
    if (error) {
        Serial.print("[Pair] JSON parse failed: ");
        Serial.println(error.c_str());
        return false;
    }

    const char *s = doc["ssid"];
    const char *p = doc["password"];
    if (!s || !p) {
        return false;  // 没有 ssid/password → 不是 WiFi 配网 JSON，静默返回
    }

    strlcpy(out_ssid, s, ssid_size);
    strlcpy(out_pass, p, pass_size);

    Serial.printf("[Pair] WiFi config updated: SSID=\"%s\", Password=\"***\"\n", out_ssid);

    return true;
}

/* ========== cTW5 状态处理函数实现 ========== */

/* --- 状态：解析 payload --- */
static ctw5_state_t ctw5_handle_parse(Ctw5Context *ctx, const char *data)
{
    if (data[0] == '{') {
        JsonDocument tmpDoc;
        DeserializationError err = deserializeJson(tmpDoc, data);
        if (!err) {
            if (tmpDoc["mqtt_server"].is<const char *>()) {
                // 二次验证模式
                ctx->isVerifyMode = true;
                const char *ms = tmpDoc["mqtt_server"];
                int mp = tmpDoc["mqtt_port"] | 0;
                if (ms) strlcpy(ctx->mqttSvr, ms, sizeof(ctx->mqttSvr));
                ctx->mqttPort = mp;
                strlcpy(ctx->otp, g_stored_otp, sizeof(ctx->otp));
            } else {
                // 首次凭证请求
                const char *acc = tmpDoc["account"];
                const char *tp  = tmpDoc["totp"];
                if (acc) {
                    strlcpy(ctx->username, acc, sizeof(ctx->username));
                    strlcpy(g_stored_username, acc, sizeof(g_stored_username));
                }
                if (tp) {
                    strlcpy(ctx->otp, tp, sizeof(ctx->otp));
                    strlcpy(g_stored_otp, tp, sizeof(g_stored_otp));
                }
            }
        } else {
            Serial.printf("[cTW5] JSON parse error: %s\n", err.c_str());
        }
    } else {
        // CSV 格式: admin,849063（按第一个逗号分割）
        const char *comma = strchr(data, ',');
        if (comma) {
            size_t uLen = comma - data;
            if (uLen >= sizeof(ctx->username)) uLen = sizeof(ctx->username) - 1;
            memcpy(ctx->username, data, uLen);
            ctx->username[uLen] = '\0';
            strlcpy(ctx->otp, comma + 1, sizeof(ctx->otp));
            strlcpy(g_stored_username, ctx->username, sizeof(g_stored_username));
            strlcpy(g_stored_otp, comma + 1, sizeof(g_stored_otp));
        } else {
            strlcpy(ctx->username, data, sizeof(ctx->username));
        }
    }

    // 获取本机 BLE MAC 地址
    {
        uint8_t mac[6];
        esp_read_mac(mac, ESP_MAC_BT);
        snprintf(ctx->bleMac, sizeof(ctx->bleMac), "%02X:%02X:%02X:%02X:%02X:%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }

    if (ctx->isVerifyMode) {
        Serial.printf("[cTW5] Verify mode: otp=\"%s\", mqtt_server=\"%s\", mqtt_port=%d\n",
                      ctx->otp, ctx->mqttSvr, ctx->mqttPort);
    } else {
        Serial.printf("[cTW5] Credential mode: username=\"%s\", otp=\"%s\", ble_mac=\"%s\"\n",
                      ctx->username, ctx->otp, ctx->bleMac);
    }

    return CTW5_WIFI_CHECK;
}

/* --- 状态：检查 WiFi 连通性 --- */
static ctw5_state_t ctw5_handle_wifi_check(Ctw5Context *ctx)
{
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[cTW5] WiFi not connected, skip.");
        return CTW5_ERROR;
    }
    return ctx->isVerifyMode ? CTW5_VERIFY_MQTT : CTW5_CRED_HTTP;
}

/* --- 状态：二次验证模式 — MQTT 直测 --- */
static ctw5_state_t ctw5_handle_verify_mqtt(Ctw5Context *ctx)
{
    /* 检测是否被新任务超驰 */
    if (g_netTaskSuperseded) {
        Serial.println("[cTW5] Verify MQTT aborted (superseded).");
        return CTW5_ERROR;
    }

    if (g_mqtt_client_id[0] == '\0') {
        Serial.println("[cTW5] Verify mode but no MQTT credentials yet.");
        return CTW5_DONE;
    }

    /* 二次收到与已保存 broker 相同的配置 → 直接确认，跳过冗余 MQTT 直测 */
    if (g_mqtt_broker[0] != '\0') {
        char expected[96];
        snprintf(expected, sizeof(expected), "mqtt://%s:%d", ctx->mqttSvr, ctx->mqttPort);
        if (strcmp(expected, g_mqtt_broker) == 0) {
            Serial.printf("[cTW5] Verify config matches stored broker, reply directly: %s\n",
                          g_mqtt_broker);
            ctx->success = true;
            return CTW5_DONE;
        }
    }

    WiFiClient mqttWiFiClient;
    PubSubClient mqttClient(mqttWiFiClient);
    mqttClient.setServer(ctx->mqttSvr, (uint16_t)ctx->mqttPort);
    mqttClient.setKeepAlive(10);
    Serial.printf("[cTW5] MQTT test: connecting to %s:%d ...\n",
                  ctx->mqttSvr, ctx->mqttPort);

    bool mqttOk = false;
    if (mqttClient.connect(g_mqtt_client_id, "", g_mqtt_password)) {
        Serial.printf("[cTW5] MQTT connected, publishing test message...\n");
        char topic[64];
        snprintf(topic, sizeof(topic), "esp32/%s/status", ctx->bleMac);
        if (mqttClient.publish(topic, "{\"status\":\"online\"}", true)) {
            Serial.printf("[cTW5] MQTT test publish OK: %s\n", topic);
            mqttOk = true;
        } else {
            Serial.println("[cTW5] MQTT publish failed.");
        }
        mqttClient.disconnect();
    } else {
        Serial.printf("[cTW5] MQTT connect failed, rc=%d\n", mqttClient.state());
    }
    mqttWiFiClient.stop();

    if (mqttOk) {
        ctx->success = true;
    } else {
        Serial.println("[cTW5] Verify mode MQTT test failed, no BLE reply.");
    }
    return CTW5_DONE;
}

/* --- 状态：凭证模式 — HTTP POST /api/pair --- */
static ctw5_state_t ctw5_handle_cred_http(Ctw5Context *ctx)
{
    // 构建请求 JSON
    JsonDocument reqDoc;
    reqDoc["username"] = ctx->username;
    reqDoc["otp"]      = ctx->otp;
    reqDoc["ble_mac"]  = ctx->bleMac;
    String jsonStr;
    serializeJson(reqDoc, jsonStr);
    Serial.printf("[cTW5] POST JSON: %s\n", jsonStr.c_str());

    // HTTP POST
    WiFiClient client;
    Serial.printf("[cTW5] Connecting to %s:%u ...\n", g_serverName, g_serverPort);

    if (!client.connect(g_serverName, g_serverPort)) {
        Serial.println("[cTW5] Failed to connect to server.");
        return CTW5_ERROR;
    }

    client.printf("POST /api/pair HTTP/1.1\r\n");
    client.printf("Host: %s:%u\r\n", g_serverName, g_serverPort);
    client.printf("Content-Type: application/json\r\n");
    client.printf("Content-Length: %u\r\n", jsonStr.length());
    client.printf("Connection: close\r\n");
    client.printf("\r\n");
    client.print(jsonStr);

    // 整块读取 HTTP 响应
    ctx->rawBuf = "";
    {
        unsigned long t0 = millis();
        while (millis() - t0 < 8000) {
            /* 检测是否被新任务超驰 */
            if (g_netTaskSuperseded) {
                Serial.println("[cTW5] HTTP wait aborted (superseded).");
                client.stop();
                return CTW5_ERROR;
            }

            if (client.available()) {
                ctx->rawBuf += (char)client.read();
                t0 = millis();
            } else if (ctx->rawBuf.length() > 0) {
                vTaskDelay(pdMS_TO_TICKS(200));
                if (!client.available()) break;
            } else {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
        }
        client.stop();
    }

    Serial.printf("[cTW5] ==== RAW RESPONSE ====\n%s\n", ctx->rawBuf.c_str());
    Serial.printf("[cTW5] ====== END ====== (raw_len=%u)\n", ctx->rawBuf.length());

    return CTW5_CRED_RESP;
}

/* --- 状态：凭证模式 — 解析 HTTP 响应 --- */
static ctw5_state_t ctw5_handle_cred_resp(Ctw5Context *ctx)
{
    // 从 rawBuf 中分离 headers 与 body
    int sepIdx = ctx->rawBuf.indexOf("\r\n\r\n");
    if (sepIdx > 0) {
        String headPart = ctx->rawBuf.substring(0, sepIdx);
        int nl = headPart.indexOf('\n');
        if (nl > 0) {
            String statusLine = headPart.substring(0, nl);
            statusLine.trim();
            int s1 = statusLine.indexOf(' ');
            int s2 = statusLine.indexOf(' ', s1 + 1);
            if (s1 > 0 && s2 > s1) {
                ctx->httpStatus = statusLine.substring(s1 + 1, s2).toInt();
            }
        }
        ctx->body = ctx->rawBuf.substring(sepIdx + 4);
        ctx->body.trim();
    } else {
        int sepIdx2 = ctx->rawBuf.indexOf("\n\n");
        if (sepIdx2 > 0) {
            String headPart = ctx->rawBuf.substring(0, sepIdx2);
            int nl = headPart.indexOf('\n');
            if (nl > 0) {
                String statusLine = headPart.substring(0, nl);
                statusLine.trim();
                int s1 = statusLine.indexOf(' ');
                int s2 = statusLine.indexOf(' ', s1 + 1);
                if (s1 > 0 && s2 > s1) {
                    ctx->httpStatus = statusLine.substring(s1 + 1, s2).toInt();
                }
            }
            ctx->body = ctx->rawBuf.substring(sepIdx2 + 2);
            ctx->body.trim();
        }
    }

    Serial.printf("[cTW5] Parsed: httpStatus=%d, body_len=%u\n", ctx->httpStatus, ctx->body.length());

    if (ctx->httpStatus != 200 || ctx->body.length() == 0) {
        Serial.printf("[cTW5] Server returned non-200 (%d) or empty body (%u).\n",
                      ctx->httpStatus, ctx->body.length());
        return CTW5_ERROR;
    }

    // 解析响应 JSON body，提取 MQTT 凭证
    JsonDocument respDoc;
    DeserializationError err = deserializeJson(respDoc, ctx->body);
    if (err) {
        Serial.printf("[cTW5] JSON parse error: %s\n", err.c_str());
        return CTW5_ERROR;
    }

    const char *statusVal = respDoc["status"];
    const char *cliId     = respDoc["mqtt_client_id"];
    const char *mqttPass  = respDoc["mqtt_password"];
    const char *broker    = respDoc["mqtt_broker"];

    if (!cliId || !mqttPass) {
        Serial.println("[cTW5] Response missing mqtt_client_id or mqtt_password.");
        return CTW5_ERROR;
    }

    // 保存 MQTT 凭证
    strlcpy(g_mqtt_client_id, cliId, sizeof(g_mqtt_client_id));
    strlcpy(g_mqtt_password, mqttPass, sizeof(g_mqtt_password));

    // 处理 broker 地址：若服务端返回 localhost，则替换为真实服务器地址
    if (broker && broker[0]) {
        strlcpy(g_mqtt_broker, broker, sizeof(g_mqtt_broker));
        // 解析 host 部分检查是否为 localhost
        const char *p = broker;
        if (strncmp(p, "mqtt://", 7) == 0) p += 7;
        if (strncmp(p, "localhost", 9) == 0 && (p[9] == ':' || p[9] == '\0')) {
            // 用配网时保存的服务器 IP 替换 localhost
            snprintf(g_mqtt_broker, sizeof(g_mqtt_broker),
                     "mqtt://%s:%s",
                     g_serverName,
                     strchr(p, ':') ? strchr(p, ':') + 1 : "1883");
        }
    }
    Serial.printf("[cTW5] MQTT creds saved: client_id=%s, broker=%s\n",
                  g_mqtt_client_id, g_mqtt_broker);
    pair_mqtt_nvs_save();

    // 保存 broker 到 ctx 供 MQTT 测试使用
    strlcpy(ctx->mqttSvr, g_mqtt_broker, sizeof(ctx->mqttSvr));

    if (statusVal && strcmp(statusVal, "paired") == 0) {
        return CTW5_CRED_MQTT;
    }

    Serial.printf("[cTW5] status=\"%s\" is not 'paired', no BLE reply.\n",
                  statusVal ? statusVal : "(null)");
    return CTW5_DONE;
}

/* --- 状态：凭证模式 — MQTT 连通性测试 --- */
static ctw5_state_t ctw5_handle_cred_mqtt(Ctw5Context *ctx)
{
    /* 检测是否被新任务超驰 */
    if (g_netTaskSuperseded) {
        Serial.println("[cTW5] Cred MQTT test aborted (superseded).");
        return CTW5_ERROR;
    }

    // 从 broker URL 解析主机和端口
    char mqttHost[64] = {0};
    uint16_t mqttPort = 1883;
    const char *broker = ctx->mqttSvr;

    if (broker && broker[0]) {
        const char *p = broker;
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
        if (strcmp(mqttHost, "localhost") == 0 || strcmp(mqttHost, "127.0.0.1") == 0) {
            strlcpy(mqttHost, g_serverName, sizeof(mqttHost));
        }
    } else {
        strlcpy(mqttHost, g_serverName, sizeof(mqttHost));
    }

    // MQTT 连通性测试
    WiFiClient mqttWiFiClient;
    PubSubClient mqttClient(mqttWiFiClient);
    mqttClient.setServer(mqttHost, mqttPort);
    mqttClient.setKeepAlive(10);
    Serial.printf("[cTW5] MQTT test: connecting to %s:%u ...\n", mqttHost, mqttPort);

    bool mqttOk = false;
    if (mqttClient.connect(g_mqtt_client_id, "", g_mqtt_password)) {
        Serial.printf("[cTW5] MQTT connected, publishing test message...\n");
        char topic[64];
        snprintf(topic, sizeof(topic), "esp32/%s/status", ctx->bleMac);
        if (mqttClient.publish(topic, "{\"status\":\"online\"}", true)) {
            Serial.printf("[cTW5] MQTT test publish OK: %s\n", topic);
            mqttOk = true;
        } else {
            Serial.println("[cTW5] MQTT publish failed.");
        }
        mqttClient.disconnect();
    } else {
        Serial.printf("[cTW5] MQTT connect failed, rc=%d\n", mqttClient.state());
    }
    mqttWiFiClient.stop();

    if (mqttOk) {
        ctx->success = true;
    } else {
        Serial.println("[cTW5] MQTT test failed, no BLE reply.");
    }
    return CTW5_DONE;
}

/* --- 状态：完成（发送 BLE 回复或记录错误日志） --- */
static ctw5_state_t ctw5_handle_done(Ctw5Context *ctx)
{
    if (ctx->success) {
        /* verify 模式下将 Broker 地址同步到全局变量（凭证模式已在 cred_resp 中写入） */
        if (ctx->isVerifyMode && ctx->mqttSvr[0] != '\0') {
            snprintf(g_mqtt_broker, sizeof(g_mqtt_broker),
                     "mqtt://%s:%d", ctx->mqttSvr, ctx->mqttPort);
            pair_mqtt_nvs_save();
            Serial.printf("[cTW5] Broker synced: %s\n", g_mqtt_broker);
        }

        bluetooth_send_string("cTW-received");

        /* MQTT 凭证获取成功 → 启动/重启 MQTT 指令监听（独立模式） */
        Serial.println("[cTW5] MQTT credentials obtained, starting MQTT command listener...");
        mqtt_cmd_reinit();
    } else if (!ctx->isVerifyMode) {
        Serial.println("[cTW5] Failed to obtain MQTT credentials, no BLE reply sent.");
    }
    return CTW5_DONE;  // 终态
}

/* ========== cTW5: 向 HTTP 服务器发送 username/otp 获取 MQTT 凭证（核心 1） ========== */
void pair_send_to_server_async(const char *payload)
{
    // 先检查服务器信息是否已配（pair 第二步）
    if (g_serverName[0] == '\0' || g_serverPort == 0) {
        Serial.println("[cTW5] Server info not configured (pair step 2 missing), abort.");
        return;
    }

    // ★ 标记之前正在运行的任务为已过时（不强制删除，让它自然退出，避免网络栈状态损坏）
    if (g_netTaskHandle != NULL) {
        Serial.println("[cTW5] Previous task superseded");
        g_netTaskSuperseded = true;  /* 通知旧任务自行中止 */
        g_netTaskHandle = NULL;
    }

    // ★ 释放旧 MQTT 客户端（内部任务+缓冲区+TLS 资源），腾出内存给新任务
    mqtt_cmd_disconnect();

    char *buf = (char *)malloc(256);
    if (!buf) return;
    strlcpy(buf, payload, 256);

    // ★ 不传 &g_netTaskHandle，由任务自身在入口设置句柄，避免 xTaskCreatePinnedToCore 写入竞态
    if (xTaskCreatePinnedToCore(
            [](void *arg) {
                // ★ 任务自身注册句柄，清除旧任务的超驰标记
                g_netTaskHandle = xTaskGetCurrentTaskHandle();
                g_netTaskSuperseded = false;

                char *data = (char *)arg;
                if (!data) {
                    if (g_netTaskHandle == xTaskGetCurrentTaskHandle()) {
                        g_netTaskHandle = NULL;
                    }
                    vTaskDelete(NULL);
                    return;
                }

                // ---- 状态机初始化 ----
                Ctw5Context ctx;
                memset(&ctx, 0, sizeof(ctx));

                // ---- 状态机主循环 ----
                ctw5_state_t state = CTW5_PARSE;
                bool running = true;
                while (running) {
                    /* 检测是否被新任务超驰（cTW7 或新 cTW5 到达） */
                    if (g_netTaskSuperseded) {
                        Serial.println("[cTW5] Superseded by newer task, aborting.");
                        break;
                    }

                    switch (state) {
                        case CTW5_PARSE:
                            state = ctw5_handle_parse(&ctx, data);
                            break;
                        case CTW5_WIFI_CHECK:
                            state = ctw5_handle_wifi_check(&ctx);
                            break;
                        case CTW5_VERIFY_MQTT:
                            state = ctw5_handle_verify_mqtt(&ctx);
                            break;
                        case CTW5_CRED_HTTP:
                            state = ctw5_handle_cred_http(&ctx);
                            break;
                        case CTW5_CRED_RESP:
                            state = ctw5_handle_cred_resp(&ctx);
                            break;
                        case CTW5_CRED_MQTT:
                            state = ctw5_handle_cred_mqtt(&ctx);
                            break;
                        case CTW5_DONE:
                            ctw5_handle_done(&ctx);
                            running = false;
                            break;
                        case CTW5_ERROR:
                            running = false;
                            break;
                    }
                }

                free(data);
                if (g_netTaskHandle == xTaskGetCurrentTaskHandle()) {
                    g_netTaskHandle = NULL;
                }
                vTaskDelete(NULL);
            },
            "cTW5_Task",
            4096,
            buf,
            1,
            NULL,   // 由任务自身 g_netTaskHandle = xTaskGetCurrentTaskHandle()
            1) != pdPASS)
    {
        Serial.println("[cTW5] Failed to create task.");
        free(buf);
    }
}

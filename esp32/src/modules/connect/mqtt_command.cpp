#include "connect.h"
#include "system.h"
#include "io.h"            /* Uart_Connected_Flag：STM32 在线状态 */
#include <ArduinoJson.h>
#include "mqtt_client.h"   /* lib/esp-mqtt 本地版本（非框架自带旧版） */

/* --- ESP-MQTT 客户端句柄 --- */
static esp_mqtt_client_handle_t g_mqttClient = NULL;

/* --- 状态标志 --- */
static bool g_mqttInitialized = false;
static volatile bool g_mqttConnected = false;   /* 当前是否已连接到 broker */

/* --- 主题缓存 --- */
static char g_mqttCmdBleMac[18]    = {0};
static char g_mqttCmdTopic[64]     = {0};  /* 订阅：esp32/{mac}/relay */
static char g_mqttCmdRespTopic[64] = {0};  /* 响应：esp32/{mac}/resp */
static char g_mqttSensorTopic[64]  = {0};  /* 上报：esp32/{mac}/sensor */

#ifndef MQTT_CMD_LOG
#define MQTT_CMD_LOG 1
#endif

#if MQTT_CMD_LOG
#define MQC_LOG(fmt, ...)  Serial.printf("[MqttCmd] " fmt "\n", ##__VA_ARGS__)
#else
#define MQC_LOG(fmt, ...)  ((void)0)
#endif

/* ========== 命令响应发布辅助 ========== */
static void mqtt_publish_response(const char *payload)
{
    if (g_mqttClient) {
        esp_mqtt_client_publish(g_mqttClient, g_mqttCmdRespTopic, payload, 0, 0, 0);
    }
}

/* ========== 传感器数据 MQTT 上报（core1 独立任务） ==========
 *
 * 数据来源：iPhone SensorStream 84B 原始包（由 iphone_sensor_share_feed 入队）。
 * 每项数据前附属性说明（unit），JSON 重打包后发布到 esp32/{mac}/sensor，
 * 由服务器侧解析；载荷同时携带 STM32 在线状态（Uart_Connected_Flag）。
 *
 * 队列用 xQueueOverwrite 只保留最新帧：传感器数据时序敏感，丢旧帧比阻塞
 * 生产者更有价值，也避免 MQTT 异步 outbox 积压，保证低延迟传递。
 *
 * iPhone 无数据时（UDP 静默/断连），任务按 MQTT_SENSOR_HEARTBEAT_MS 周期
 * 发送心跳帧（仅含 ts + stm32.online，无 accel/gyro/orient/gps 字段），
 * 保证服务器始终能区分“设备在线但无传感器数据”与“设备离线”，
 * STM32 在线状态仍持续推送。
 *
 * MQTT 未连接/断连期间（g_mqttConnected=false）不发布任何帧，避免消息堆积
 * 到 outbox 或阻塞本任务；队列仍保留最新一帧，重连成功后立即补发。
 */

#define MQTT_SENSOR_QUEUE_LEN   1      /* 只保留最新一帧 */
#define MQTT_SENSOR_TASK_STACK  4096
#define MQTT_SENSOR_TASK_PRIO   1
#define MQTT_SENSOR_PKT_LEN     84     /* iPhone SensorStream 完整包长 */
#define MQTT_SENSOR_HEARTBEAT_MS 1000  /* iPhone 无数据时的心跳上报周期（1s，WS 秒级同步） */

typedef struct {
    uint8_t data[MQTT_SENSOR_PKT_LEN];
    size_t  len;
} SensorReportMsg_t;

static QueueHandle_t  s_sensor_queue       = NULL;
static TaskHandle_t   s_sensor_task_handle = NULL;

/* 小端读取浮点（ESP32 原生小端，直接 memcpy） */
static inline float  rd_f32(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline double rd_f64(const uint8_t *p) { double v; memcpy(&v, p, 8); return v; }

static void mqtt_sensor_publish(const uint8_t *p, bool has_data)
{
    JsonDocument doc;
    doc["type"] = "sensor";
    doc["ts"]   = (uint64_t)(esp_timer_get_time() / 1000ULL);

    /* STM32 在线状态（UART 心跳链路，0=离线 1=在线） */
    doc["stm32"]["online"] = (Uart_Connected_Flag != 0);

    if (has_data && p != NULL) {
        uint64_t imu_ns = 0;   memcpy(&imu_ns, p + 0, 8);
        int32_t  gps_status = 0; memcpy(&gps_status, p + 80, 4);
        if (imu_ns) doc["ts"] = (uint64_t)(imu_ns / 1000000ULL);

        /* IMU 三项：加速度 / 角速度 / 姿态四元数，各附属性(unit)说明 */
        doc["accel"]["unit"] = "m/s^2";
        doc["accel"]["x"] = rd_f32(p + 8);
        doc["accel"]["y"] = rd_f32(p + 12);
        doc["accel"]["z"] = rd_f32(p + 16);

        doc["gyro"]["unit"] = "rad/s";
        doc["gyro"]["x"] = rd_f32(p + 20);
        doc["gyro"]["y"] = rd_f32(p + 24);
        doc["gyro"]["z"] = rd_f32(p + 28);

        doc["orient"]["unit"] = "quat";
        doc["orient"]["x"] = rd_f32(p + 32);
        doc["orient"]["y"] = rd_f32(p + 36);
        doc["orient"]["z"] = rd_f32(p + 40);
        doc["orient"]["w"] = rd_f32(p + 44);

        /* 其它数据：GPS */
        doc["gps"]["lat"]    = rd_f64(p + 56);
        doc["gps"]["lon"]    = rd_f64(p + 64);
        doc["gps"]["alt"]    = rd_f64(p + 72);
        doc["gps"]["status"] = gps_status;
    }

    char buf[512];
    int n = (int)serializeJson(doc, buf, sizeof(buf));
    if (g_mqttClient && g_mqttConnected) {
        esp_mqtt_client_publish(g_mqttClient, g_mqttSensorTopic, buf, n, 0, 0);
    }
}

static void mqtt_sensor_report_task(void *pvParam)
{
    (void)pvParam;
    SensorReportMsg_t msg;
    for (;;) {
        BaseType_t got = xQueueReceive(s_sensor_queue, &msg,
                                       pdMS_TO_TICKS(MQTT_SENSOR_HEARTBEAT_MS));
        /* 未连接：跳过发布，避免消息堆积到 outbox / 阻塞本任务 */
        if (!g_mqttClient || !g_mqttConnected) continue;
        if (got == pdTRUE && msg.len == MQTT_SENSOR_PKT_LEN) {
            mqtt_sensor_publish(msg.data, true);      /* 完整帧：含 IMU/GPS */
        } else {
            mqtt_sensor_publish(NULL, false);          /* 心跳：iPhone 无数据 */
        }
    }
}

/* 对外：入队原始传感器包（由 iphone_sensor_share_feed 调用） */
void mqtt_sensor_feed(const uint8_t *data, size_t len)
{
    if (!s_sensor_queue || !data || len == 0) return;
    SensorReportMsg_t msg;
    msg.len = (len <= sizeof(msg.data)) ? len : sizeof(msg.data);
    memcpy(msg.data, data, msg.len);
    xQueueOverwrite(s_sensor_queue, &msg);   /* 保最新，丢旧帧 */
}

/* ========== 命令处理函数 ========== */

static void mqtt_cmd_action_sample(JsonDocument &params)
{
    (void)params;

    MQC_LOG("[Action] sample — triggered (no-op)");

    JsonDocument resp;
    resp["cmd"]    = "sample";
    resp["status"] = "ok";

    String respStr;
    serializeJson(resp, respStr);
    mqtt_publish_response(respStr.c_str());

    MQC_LOG("[Action] sample — response sent: %s", respStr.c_str());
}

/*
 * ping 动作 — 接收在线探测 ping，立即回复 ACK。
 * 用于 Android MqttHealthMonitor 检测 ESP32 是否在线并测量指令延迟。
 *
 * 收到格式：{"cmd":"ping"}
 * 返回格式：{"cmd":"ping","status":"ok"}
 */
static void mqtt_cmd_action_ping(JsonDocument &params)
{
    (void)params;

    MQC_LOG("[Action] ping — responding");

    JsonDocument resp;
    resp["cmd"]    = "ping";
    resp["status"] = "ok";

    String respStr;
    serializeJson(resp, respStr);
    mqtt_publish_response(respStr.c_str());

    MQC_LOG("[Action] ping — response sent: %s", respStr.c_str());
}

/*
 * move 动作 — 解析运动控制参数，限频后通过 UART 发送到 STM32。
 *
 * 收到格式：{"cmd":"move","params":{"speed":0,"speed_x":0.05,"speed_y":0.29,"steering":0.05}}
 * 返回格式：{"cmd":"move","status":"ok"} 或 "rate_limited"/"uart_disconnected"/"error"
 */
static void mqtt_cmd_action_move(JsonDocument &params)
{
    float speed    = params["speed"]    | 0.0f;
    float speed_x  = params["speedX"] | params["speed_x"] | 0.0f;
    float speed_y  = params["speedY"] | params["speed_y"] | 0.0f;
    float steering = params["steering"] | 0.0f;

    const char *status = move_control_send(speed, speed_x, speed_y, steering);

    MQC_LOG("[Action] move — status=%s (%.3f, %.3f, %.3f, %.3f)",
            status, speed, speed_x, speed_y, steering);

    JsonDocument resp;
    resp["cmd"]    = "move";
    resp["status"] = status;

    String respStr;
    serializeJson(resp, respStr);
    mqtt_publish_response(respStr.c_str());
}

/* ========== 命令表 ========== */

typedef struct {
    const char *cmd;
    void (*handler)(JsonDocument&);
} MqttCmdEntry;

static const MqttCmdEntry g_mqttCmdTable[] = {
    { "sample", mqtt_cmd_action_sample },
    { "ping",   mqtt_cmd_action_ping },
    { "move",   mqtt_cmd_action_move },
    /* ──── 后续动作在此追加 ──── */
};
static const size_t g_mqttCmdTableSize =
    sizeof(g_mqttCmdTable) / sizeof(g_mqttCmdTable[0]);

/* ========== 消息解析与分发 ========== */

static void mqtt_handle_data(const char *data, int data_len)
{
    char buf[256];
    size_t copyLen = (data_len < (int)(sizeof(buf) - 1)) ? data_len : (int)(sizeof(buf) - 1);
    memcpy(buf, data, copyLen);
    buf[copyLen] = '\0';

    MQC_LOG("Received: %s", buf);

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, buf);
    if (err) {
        MQC_LOG("JSON parse error: %s", err.c_str());
        return;
    }

    const char *cmdName = doc["cmd"];
    if (!cmdName || cmdName[0] == '\0') {
        MQC_LOG("Missing \"cmd\" field, ignored.");
        return;
    }

    JsonDocument params;
    if (doc["params"].is<JsonObject>()) {
        params = doc["params"].as<JsonObject>();
    }

    for (size_t i = 0; i < g_mqttCmdTableSize; i++) {
        if (strcmp(cmdName, g_mqttCmdTable[i].cmd) == 0) {
            MQC_LOG("Dispatching cmd=\"%s\"", cmdName);
            g_mqttCmdTable[i].handler(params);
            return;
        }
    }

    MQC_LOG("Unknown cmd=\"%s\", ignored.", cmdName);
}

/* ========== ESP-MQTT 事件回调 ==========
 *
 * ESP-MQTT 内置自动重连、keepalive、任务调度。
 * 我们只需在事件中处理：CONNECTED → 订阅主题，DATA → 解析分发。
 * 无需手动状态机或 keepalive 线程。
 */

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    (void)handler_args;
    (void)base;

    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        g_mqttConnected = true;
        MQC_LOG("Connected, subscribing to %s", g_mqttCmdTopic);
        esp_mqtt_client_subscribe(event->client, g_mqttCmdTopic, 0);
        break;

    case MQTT_EVENT_DISCONNECTED:
        g_mqttConnected = false;
        MQC_LOG("Disconnected (auto-reconnect pending)");
        break;

    case MQTT_EVENT_DATA:
        /* 注意：超长消息会分片，当前指令 JSON < 256B 可安全忽略分片 */
        mqtt_handle_data(event->data, event->data_len);
        break;

    case MQTT_EVENT_ERROR:
        g_mqttConnected = false;   /* TCP/TLS 传输错误 → 连接已不可用 */
        MQC_LOG("Error event");
        if (event->error_handle &&
            event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
            MQC_LOG("  transport err: sock=%d",
                    event->error_handle->esp_transport_sock_errno);
        }
        break;

    default:
        break;
    }
}

/* ========== 构建 Broker URI ========== */

static void mqtt_build_uri(char *uri, size_t uriSize)
{
    char mqttHost[64] = {0};
    uint16_t mqttPort = 1883;

    if (g_mqtt_broker[0] != '\0') {
        const char *p = g_mqtt_broker;
        if (strncmp(p, "mqtt://", 7) == 0) p += 7;
        const char *colon = strchr(p, ':');
        if (colon) {
            size_t hostLen = colon - p;
            if (hostLen >= sizeof(mqttHost))
                hostLen = sizeof(mqttHost) - 1;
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

    if (mqttHost[0] == '\0') {
        uri[0] = '\0';
        return;
    }

    snprintf(uri, uriSize, "mqtt://%s:%u", mqttHost, mqttPort);
}

/* ========== 公开接口 ========== */

void mqtt_cmd_init(void)
{
    if (g_mqttInitialized) {
        MQC_LOG("Already initialized, skip.");
        return;
    }

    /* 获取 BLE MAC 地址 */
    {
        uint8_t mac[6];
        esp_read_mac(mac, ESP_MAC_BT);
        snprintf(g_mqttCmdBleMac, sizeof(g_mqttCmdBleMac),
                 "%02X:%02X:%02X:%02X:%02X:%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }

    snprintf(g_mqttCmdTopic, sizeof(g_mqttCmdTopic),
             "esp32/%s/relay", g_mqttCmdBleMac);
    snprintf(g_mqttCmdRespTopic, sizeof(g_mqttCmdRespTopic),
             "esp32/%s/resp", g_mqttCmdBleMac);
    snprintf(g_mqttSensorTopic, sizeof(g_mqttSensorTopic),
             "esp32/%s/sensors", g_mqttCmdBleMac);

    /* 构建 broker URI */
    char mqttUri[128] = {0};
    mqtt_build_uri(mqttUri, sizeof(mqttUri));
    if (mqttUri[0] == '\0') {
        MQC_LOG("No broker configured, cannot init.");
        return;
    }

    MQC_LOG("Initializing: uri=%s, topic=%s", mqttUri, g_mqttCmdTopic);

    /* 配置 ESP-MQTT 客户端 */
    esp_mqtt_client_config_t cfg = {};
    cfg.broker.address.uri                = mqttUri;
    cfg.credentials.client_id             = g_mqtt_client_id;
    cfg.credentials.authentication.password = g_mqtt_password;
    cfg.session.keepalive                 = 15;
    /* 使用默认自动重连（10s 间隔），不设 disable_auto_reconnect */

    g_mqttClient = esp_mqtt_client_init(&cfg);
    if (!g_mqttClient) {
        MQC_LOG("esp_mqtt_client_init() failed.");
        return;
    }

    esp_mqtt_client_register_event(g_mqttClient, MQTT_EVENT_ANY,
                                   mqtt_event_handler, NULL);
    esp_mqtt_client_start(g_mqttClient);

    /* 传感器上报队列 + core1 任务（仅创建一次，reinit 时保留） */
    if (s_sensor_queue == NULL) {
        s_sensor_queue = xQueueCreate(MQTT_SENSOR_QUEUE_LEN, sizeof(SensorReportMsg_t));
    }
    if (s_sensor_task_handle == NULL && s_sensor_queue) {
        xTaskCreatePinnedToCore(mqtt_sensor_report_task, "MqttSensor",
                                MQTT_SENSOR_TASK_STACK, NULL, MQTT_SENSOR_TASK_PRIO,
                                &s_sensor_task_handle, 1 /* Core 1 */);
    }

    g_mqttInitialized = true;
    MQC_LOG("Initialized. Cmd topic: %s", g_mqttCmdTopic);
}

void mqtt_cmd_disconnect(void)
{
    if (!g_mqttInitialized || !g_mqttClient) {
        return;
    }

    /* 先注销事件回调（用 unregister，而非 register NULL，避免 assert），再 stop → destroy */
    esp_mqtt_client_unregister_event(g_mqttClient, MQTT_EVENT_ANY, mqtt_event_handler);
    esp_mqtt_client_stop(g_mqttClient);
    esp_mqtt_client_destroy(g_mqttClient);
    g_mqttClient = NULL;
    g_mqttInitialized = false;
    g_mqttConnected = false;

    /* 清理传感器上报任务与队列 */
    if (s_sensor_task_handle) {
        vTaskDelete(s_sensor_task_handle);
        s_sensor_task_handle = NULL;
    }
    if (s_sensor_queue) {
        vQueueDelete(s_sensor_queue);
        s_sensor_queue = NULL;
    }

    MQC_LOG("Disconnected.");
}

void mqtt_cmd_reinit(void)
{
    MQC_LOG("Re-initializing...");
    mqtt_cmd_disconnect();
    mqtt_cmd_init();
}

bool mqtt_cmd_is_initialized(void)
{
    return g_mqttInitialized;
}

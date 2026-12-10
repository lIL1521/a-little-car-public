/**
 * @file wifi_connect_1.cpp
 * @brief 新 WiFi 连接逻辑 —— 事件驱动 + 引用 net_connect 架构模式
 *
 * ========== net_connect 引用说明 ==========
 * 本模块引用 lib/net_connect 的以下设计模式:
 *   1. net_wifi_sta_config_t          → wifi1_credentials 静态配置存储
 *   2. net_configure_wifi_sta()       → wifi1_set_credentials()
 *   3. net_connect_wifi() 的事件驱动模型 → esp_event_handler 注册
 *   4. wifi_connect_cleanup_handlers() → wifi1_unregister_handlers()
 *
 * ⚠ 注意: net_connect 库在此 PlatformIO 项目中因 Kconfig 依赖未编译
 *   (CONFIG_NET_CONNECT_WIFI 未定义，且 idf_component_register 不被
 *   PlatformIO 识别)。故仅引用其架构设计，实际 WiFi 操作通过 Arduino
 *   WiFi.h 完成。
 *
 * ========== 设计决策 ==========
 * - API: Arduino WiFi.h（与现有代码一致）
 * - 凭证: 包装 net_configure_wifi_sta() 模式，运行时动态传入
 * - 兼容: 维护 g_networkStatus / wifi_forced_off 等全局变量
 * - 模型: 事件驱动 (esp_event_handler)
 * - 重连: ESP-IDF 内置自动重连 (esp_wifi_set_auto_reconnect)
 */

#include "./connect.h"
#include "./system.h"
#include <esp_event.h>
#include <esp_wifi_default.h>

// ==================== 内部状态枚举 ====================
typedef enum {
    WIFI1_IDLE,           // 空闲（射频可能开或关，但未连接）
    WIFI1_CONNECTING_AP,  // 正在关联 AP（已发送连接请求，等待关联事件）
    WIFI1_CONNECTING_IP,  // AP 已关联，等待 DHCP 获取 IP
    WIFI1_CONNECTED,      // 已连接（有 IP，网络可用）
    WIFI1_FORCED_OFF,     // 强制关闭（cTW3 / 超时自我保护）
} wifi1_state_t;

static const char *WIFI1_TAG = "[WiFi1]";
static wifi1_state_t g_wifi1_state = WIFI1_IDLE;
static bool g_wifi1_handlers_registered = false;

// 重连控制（引用 net_connect 的 s_retry_num + max_retry 模式）
static int  g_wifi1_retry_count = 0;
static int  g_wifi1_max_retry   = 3;       // 最大重试次数（与 net_connect Kconfig 默认一致）
static bool g_wifi1_reconnect_pending = false;

// ==================== 命令队列（事件驱动） ====================
// 引用 net_connect 的队列/信号量驱动模式
typedef enum {
    WIFI1_CMD_NONE = 0,
    WIFI1_CMD_CONNECT,
    WIFI1_CMD_DISCONNECT,
    WIFI1_CMD_FORCE_OFF,
    WIFI1_CMD_WAKE,
    WIFI1_CMD_RESTART,
    WIFI1_CMD_UPDATE_CREDENTIALS,
} wifi1_cmd_t;

static QueueHandle_t g_wifi1_queue = NULL;

// ==================== 事件处理器 ====================

/** WiFi 关联成功 → 等待 DHCP */
static void wifi1_on_sta_connected(void *arg, esp_event_base_t base,
                                   int32_t event_id, void *event_data)
{
    (void)arg; (void)base; (void)event_id; (void)event_data;
    Serial.printf("%s AP associated, waiting for IP...\n", WIFI1_TAG);
    g_wifi1_state = WIFI1_CONNECTING_IP;

    // 兼容: 网络状态置为"不确定"
    g_networkStatus = 0;
    off_logged = false;
}

/** 获取到 IP → 网络可用（重置重试计数，类似 net_connect 的 example_handler_on_sta_got_ip） */
static void wifi1_on_sta_got_ip(void *arg, esp_event_base_t base,
                                int32_t event_id, void *event_data)
{
    (void)arg; (void)base; (void)event_id;
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    Serial.printf("%s Got IPv4: " IPSTR "\n", WIFI1_TAG, IP2STR(&event->ip_info.ip));
    Serial.printf("======== WiFi Connected! IP: " IPSTR " ========\n", IP2STR(&event->ip_info.ip));

    g_wifi1_state = WIFI1_CONNECTED;
    g_networkStatus = 1;      // 兼容: 网络可用
    ever_connected = true;    // 兼容
    off_logged = false;       // 兼容

    g_wifi1_retry_count = 0;           // 连接成功，重置重试
    g_wifi1_reconnect_pending = false;

    notifyNetworkUp();

    // WiFi 就绪后尝试恢复 MQTT（若此前被 mqtt_cmd_disconnect 停止）
    // ESP-MQTT 内部有 g_mqttInitialized 守卫，不会重复初始化
    mqtt_cmd_init();
}

/** WiFi 断开连接 — 标记重连（引用 net_connect 的 example_handler_on_wifi_disconnect 模式） */
static void wifi1_on_sta_disconnected(void *arg, esp_event_base_t base,
                                      int32_t event_id, void *event_data)
{
    (void)arg; (void)base; (void)event_id;
    wifi_event_sta_disconnected_t *disconn = (wifi_event_sta_disconnected_t *)event_data;
    Serial.printf("%s Disconnected, reason=%d\n", WIFI1_TAG, disconn->reason);

    // 漫游时不改变状态
    if (disconn->reason == WIFI_REASON_ROAMING) {
        Serial.printf("%s Roaming, ignore\n", WIFI1_TAG);
        return;
    }

    g_wifi1_state = WIFI1_IDLE;
    g_networkStatus = -1;     // 兼容
    off_logged = false;       // 兼容

    // 重连逻辑（类似 net_connect 的 s_retry_num + max_retry 判断）
    g_wifi1_retry_count++;
    if (g_wifi1_retry_count <= g_wifi1_max_retry) {
        Serial.printf("%s Reconnect attempt %d/%d\n", WIFI1_TAG,
                      g_wifi1_retry_count, g_wifi1_max_retry);
        g_wifi1_reconnect_pending = true;
    } else {
        Serial.printf("%s Max retries (%d) reached, stop reconnecting\n",
                      WIFI1_TAG, g_wifi1_max_retry);
    }
}

// ==================== 处理器注册/注销 ====================

static void wifi1_register_handlers(void)
{
    if (g_wifi1_handlers_registered) return;

    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED,
                               &wifi1_on_sta_connected, NULL);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                               &wifi1_on_sta_disconnected, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                               &wifi1_on_sta_got_ip, NULL);

    g_wifi1_handlers_registered = true;
    Serial.printf("%s Event handlers registered\n", WIFI1_TAG);
}

static void wifi1_unregister_handlers(void)
{
    if (!g_wifi1_handlers_registered) return;

    esp_event_handler_unregister(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED,
                                 &wifi1_on_sta_connected);
    esp_event_handler_unregister(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                                 &wifi1_on_sta_disconnected);
    esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                 &wifi1_on_sta_got_ip);

    g_wifi1_handlers_registered = false;
    Serial.printf("%s Event handlers unregistered\n", WIFI1_TAG);
}

// ==================== 新 API 函数 ====================

/**
 * @brief 配置 WiFi 凭证（引用 net_configure_wifi_sta() 的配置存储模式）
 *
 * 类似 net_configure_wifi_sta() 的静态配置存储:
 * - net_connect: 将配置存入 s_wifi_sta_config，返回 handle
 * - 本实现:     将配置存入全局 ssid/password（兼容层）
 */
void wifi1_set_credentials(const char *new_ssid, const char *new_password)
{
    if (!new_ssid || !new_password) return;
    strlcpy(ssid, new_ssid, sizeof(ssid));
    strlcpy(password, new_password, sizeof(password));
    Serial.printf("%s Credentials updated: SSID=\"%s\"\n", WIFI1_TAG, ssid);
}

/** 发起 WiFi 连接（非阻塞，事件驱动） */
void wifi1_connect(void)
{
    if (g_wifi1_state == WIFI1_FORCED_OFF) {
        Serial.printf("%s Cannot connect: WiFi is FORCED_OFF\n", WIFI1_TAG);
        return;
    }

    wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) {
        Serial.printf("%s Already connected (status=WL_CONNECTED)\n", WIFI1_TAG);
        return;
    }

    Serial.printf("%s Connecting to \"%s\"...\n", WIFI1_TAG, ssid);

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    g_wifi1_state = WIFI1_CONNECTING_AP;
    g_networkStatus = 0;
    connect_requested = false;   // 兼容: 消费请求
}

/** 断开 WiFi 并关闭射频（安全释放 UDP，停止 MQTT） */
void wifi1_disconnect(void)
{
    Serial.printf("%s Disconnecting WiFi...\n", WIFI1_TAG);

    // 先停止 MQTT（ESP-MQTT 虽会自恢复，但关 WiFi 后重试是浪费）
    mqtt_cmd_disconnect();

    // 引用 repair_mode.cpp 的经验: 先关 UDP 再关 WiFi
    ntp_stop_udp();

    WiFi.disconnect(true, true);
    WiFi.mode(WIFI_OFF);

    g_wifi1_state = WIFI1_IDLE;
    g_networkStatus = -1;
}

/** 强制关闭 WiFi（cTW3 兼容） */
void wifi1_force_off(void)
{
    if (g_wifi1_state == WIFI1_FORCED_OFF) {
        if (!off_logged) {
            Serial.printf("%s Already FORCED_OFF\n", WIFI1_TAG);
            off_logged = true;
        }
        return;
    }
    Serial.printf("%s Force WiFi OFF\n", WIFI1_TAG);
    wifi1_disconnect();
    g_wifi1_state = WIFI1_FORCED_OFF;
    wifi_forced_off = true;    // 兼容
}

/** 唤醒 WiFi（cTW1 兼容） */
void wifi1_wake(void)
{
    Serial.printf("%s Wake WiFi\n", WIFI1_TAG);
    wifi_forced_off = false;   // 兼容

    // 重置重试计数（用户主动唤醒，允许重新建立连接）
    g_wifi1_retry_count = 0;
    g_wifi1_reconnect_pending = false;

    if (g_wifi1_state == WIFI1_FORCED_OFF) {
        g_wifi1_state = WIFI1_IDLE;
    }
    wifi1_connect();
}

/** 完全重启 WiFi */
void wifi1_restart(void)
{
    Serial.printf("%s Restart WiFi\n", WIFI1_TAG);

    // 重置兼容全局变量
    wifi_forced_off = false;
    ever_connected = false;
    off_logged = false;

    // 重置重试计数（用户主动重启，允许重新建立连接）
    g_wifi1_retry_count = 0;
    g_wifi1_reconnect_pending = false;

    // 重置内部状态
    g_wifi1_state = WIFI1_IDLE;
    g_networkStatus = 0;

    // 重新打开 STA 模式并发起连接
    WiFi.mode(WIFI_STA);
    wifi1_connect();
}

/** 获取当前网络状态（兼容 g_networkStatus 读取） */
int wifi1_get_network_status(void)
{
    return g_networkStatus;
}

// ==================== 后台任务 ====================

/**
 * @brief 新 WiFi 管理任务（事件驱动 + 兼容轮询）
 *
 * 区别于旧版的纯轮询模式,本任务:
 * 1. 注册事件处理器 → 由事件驱动状态转换
 * 2. 启用 ESP-IDF 驱动层自动重连
 * 3. 每次循环检查兼容全局变量（被 bluetooth_se_do/repair_mode 写入）
 * 4. 轮询间隔 500ms（低频率，事件驱动不依赖快速轮询）
 */
void wifi1_task(void *pvParameters)
{
    (void)pvParameters;

    // --- 注册事件处理器 ---
    wifi1_register_handlers();

    Serial.printf("%s Starting event-driven WiFi management\n", WIFI1_TAG);

    // --- 优先从 NVS 加载 WiFi 凭证（若无则使用硬编码默认值） ---
    pair_wifi_nvs_load();

    // --- 首次连接 ---
    wifi1_connect();

    // --- 主循环 ---
    while (1) {
        // ---------------------------------------------------------------
        // 0) wifi_forced_off 检测（优先级最高）
        //    语义: 外部模块(cTW7)接管 WiFi 控制,本模块让行。
        //    注意: 绝不修改 g_networkStatus / off_logged —— 事件处理器
        //    会正确跟踪实际 WiFi 状态,即使 cTW7 正在操作 WiFi 硬件。
        // ---------------------------------------------------------------
        if (wifi_forced_off) {
            if (g_wifi1_state != WIFI1_FORCED_OFF) {
                Serial.printf("%s [compat] External module took over WiFi, yielding...\n", WIFI1_TAG);
                g_wifi1_state = WIFI1_FORCED_OFF;
                // 不修改 g_networkStatus/off_logged — 事件处理器已正确追踪
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;   // 跳过所有 WiFi 管理操作
        }

        // ---------------------------------------------------------------
        // 0.1) 从外部接管恢复
        //    清除条件: wifi_forced_off == false && 内部状态仍为 FORCED_OFF
        //    首次恢复时,根据实际 WiFi 状态同步,避免重复连接/错误状态。
        // ---------------------------------------------------------------
        if (g_wifi1_state == WIFI1_FORCED_OFF) {
            Serial.printf("%s [compat] Resuming WiFi control\n", WIFI1_TAG);

            // 重置重试计数（外部接管期间可能累积了错误的重试计数）
            g_wifi1_retry_count = 0;
            g_wifi1_reconnect_pending = false;

            if (WiFi.status() == WL_CONNECTED) {
                // cTW7 已成功连接,直接同步状态
                g_wifi1_state = WIFI1_CONNECTED;
                g_networkStatus = 1;
                ever_connected = true;
                notifyNetworkUp();
                // 恢复 MQTT（cTW7 可能已调过 mqtt_cmd_init,内部有守卫防重复）
                mqtt_cmd_init();
                Serial.printf("%s [compat] WiFi already connected, synced\n", WIFI1_TAG);
            } else {
                // 外部模块未连接成功,重新发起连接
                g_wifi1_state = WIFI1_IDLE;
                g_networkStatus = 0;
                wifi1_connect();
            }

            // 消费外部模块可能遗留的 connect_requested (repair_mode fallback 路径)
            connect_requested = false;
        }

        // ---------------------------------------------------------------
        // 1) 处理事件驱动的重连请求（由 wifi1_on_sta_disconnected 设置）
        // ---------------------------------------------------------------
        if (g_wifi1_reconnect_pending) {
            g_wifi1_reconnect_pending = false;
            Serial.printf("%s Event-driven reconnect...\n", WIFI1_TAG);
            wifi1_connect();
        }

        // ---------------------------------------------------------------
        // 2) 处理兼容全局变量（被 bluetooth_se_do / repair_mode 通过旧 API 写入）
        // ---------------------------------------------------------------
        if (connect_requested) {
            connect_requested = false;
            if (WiFi.status() != WL_CONNECTED) {
                wifi1_connect();
            }
        }

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

/**
 * @brief 创建新 WiFi 任务（替换旧 wifi_setup 的入口）
 *
 * 栈大小 4096：事件驱动模式不需要大栈（无需阻塞式 while 循环等待连接）
 */
void wifi1_setup(void)
{
    xTaskCreatePinnedToCore(
        wifi1_task,
        "WiFi1Task",
        4096,
        NULL,
        3,
        NULL,
        0
    );
    Serial.printf("%s Task created (stack=4096, core=0, pri=3)\n", WIFI1_TAG);
}
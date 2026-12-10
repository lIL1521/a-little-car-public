#include "connect.h"
#include "system.h"
#include <string.h>
#include "esp_log.h"
#include "mdns.h"

static const char *TAG = "ser_mdns";

// ================= mDNS 配置 =================
#define MDNS_HOSTNAME      "littlecar"
#define MDNS_INSTANCE      "Little Car Server"
#define MDNS_SERVICE_TYPE  "_littlecar"
#define MDNS_SERVICE_PROTO "_tcp"
#define MDNS_SERVICE_PORT   9963

static bool mdns_is_running = false;
volatile bool g_mdns_initialized = false;

// 确保每次循环都重新读取全局变量，不受编译器优化影响
#define READ_NET_STATUS()  (*(volatile int *)&g_networkStatus)

/**
 * 判断网络是否就绪：g_networkStatus==1 或 WiFi 实际已连接（双保险）
 * Arduino ESP32 的 IP_EVENT_STA_GOT_IP 事件处理器可能不触发，
 * 仅靠 g_networkStatus 会导致 mDNS 永远无法启动。
 */
static inline bool is_network_ready(void) {
    int ns = READ_NET_STATUS();
    if (ns == 1) return true;
    // 回退：直接检查 WiFi 状态（NTP 等模块已靠此正常工作）
    if (WiFi.status() == WL_CONNECTED) {
        return true;
    }
    return false;
}

/**
 * 将 mDNS 绑定到 WiFi STA 网口并启用 IPv4 公告。
 * mdns_init() 内部在 IP 获取后可能错过 IP_EVENT，需显式绑定。
 */
static void ser_mdns_attach_netif(void)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif) {
        esp_err_t err = mdns_netif_action(netif,
            (mdns_event_actions_t)(MDNS_EVENT_ENABLE_IP4 | MDNS_EVENT_ANNOUNCE_IP4));
        if (err == ESP_OK) {
            Serial.printf("[%s] mDNS netif attached (STA)\n", TAG);
        } else {
            Serial.printf("[%s] mDNS netif attach failed: %s\n", TAG, esp_err_to_name(err));
        }
    } else {
        Serial.printf("[%s] STA netif not found\n", TAG);
    }
}

// ================= mDNS 启动与停止 =================
static esp_err_t start_mdns_service(void) {
    if (mdns_is_running) return ESP_OK;

    Serial.printf("[%s] Starting mDNS service...\n", TAG);
    Serial.printf("[%s] WiFi.status=%d g_networkStatus=%d\n", TAG, WiFi.status(), READ_NET_STATUS());

    esp_err_t err = mdns_init();
    if (err != ESP_OK) {
        Serial.printf("[%s] mdns_init failed: %s\n", TAG, esp_err_to_name(err));
        return err;
    }

    // 显式绑定网口并发送 IPv4 公告（弥补 IP_EVENT 可能已错过的窗口）
    ser_mdns_attach_netif();

    err = mdns_hostname_set(MDNS_HOSTNAME);
    if (err != ESP_OK) {
        Serial.printf("[%s] mdns_hostname_set failed: %s\n", TAG, esp_err_to_name(err));
        mdns_free();
        return err;
    }

    mdns_instance_name_set(MDNS_INSTANCE);

    err = mdns_service_add(NULL, MDNS_SERVICE_TYPE, MDNS_SERVICE_PROTO,
                           MDNS_SERVICE_PORT, NULL, 0);
    if (err != ESP_OK) {
        Serial.printf("[%s] mdns_service_add failed: %s\n", TAG, esp_err_to_name(err));
    }

    mdns_is_running = true;
    g_mdns_initialized = true;
    Serial.printf("[%s] mDNS started. Host: %s.local, Service: %s.%s, Port: %d\n",
             TAG, MDNS_HOSTNAME, MDNS_SERVICE_TYPE, MDNS_SERVICE_PROTO, MDNS_SERVICE_PORT);
    return ESP_OK;
}

static void stop_mdns_service(void) {
    if (!mdns_is_running) return;

    Serial.printf("[%s] Stopping mDNS service...\n", TAG);
    mdns_free();
    mdns_is_running = false;
    g_mdns_initialized = false;
}

// ================= mDNS 管理任务 (基于 g_networkStatus + WiFi.status 双保险) =================
static void mdns_manager_task(void *pvParameters) {
    int last_net_ready = -2;  // 从未设置的初始值
    int last_gns = -2;

    while (1) {
        int gns = READ_NET_STATUS();
        bool ready = is_network_ready();
        int net_ready = ready ? 1 : 0;

        // 诊断：g_networkStatus 变化时打印
        if (gns != last_gns) {
            Serial.printf("[%s] g_networkStatus: %d → %d  WiFi.status=%d  mdns_is_running=%d\n",
                     TAG, last_gns, gns, WiFi.status(), mdns_is_running);
            last_gns = gns;
        }

        // net_ready 从 0→1：网络连通，启动 mDNS
        if (net_ready == 1 && last_net_ready != 1) {
            Serial.printf("[%s] Network READY (g_networkStatus=%d, WiFi.status=%d)\n",
                     TAG, gns, WiFi.status());
            if (!mdns_is_running) {
                start_mdns_service();
            }
        }
        // net_ready 从 1→0：网络断开，停止 mDNS
        else if (net_ready != 1 && last_net_ready == 1) {
            Serial.printf("[%s] Network LOST (g_networkStatus=%d, WiFi.status=%d)\n",
                     TAG, gns, WiFi.status());
            if (mdns_is_running) {
                stop_mdns_service();
            }
        }

        last_net_ready = net_ready;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

// ================= 初始化入口 =================
void ser_mdns_init(void) {
    xTaskCreate(mdns_manager_task, "mdns_task", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "mDNS manager task created.");
}

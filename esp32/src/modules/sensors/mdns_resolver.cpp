#include "mdns_resolver.h"
#include <string.h>
#include "esp_log.h"
#include "mdns.h"
#include "lwip/inet.h"
#include "esp_netif.h"

static const char *TAG = "mdns_resolver";

/* ser_mdns.cpp 中配置的本机 mDNS 主机名（不含 .local） */
#define MDNS_LOCAL_HOSTNAME "littlecar"

esp_err_t mdns_resolve_host(const char *hostname, uint32_t timeout_ms,
                            char *ip_str, size_t ip_str_len)
{
    if (!hostname || !ip_str || ip_str_len < 16) {
        return ESP_ERR_INVALID_ARG;
    }

    // ── 剥离 .local 后缀（本地 mDNS 库会自行追加） ──
    char stripped[128];
    const char *query_name = hostname;
    const char *dot_local = strstr(hostname, ".local");
    if (dot_local && (dot_local[6] == '\0' || dot_local[6] == '.')) {
        size_t base_len = dot_local - hostname;
        if (base_len < sizeof(stripped)) {
            memcpy(stripped, hostname, base_len);
            stripped[base_len] = '\0';
            query_name = stripped;
        }
    }

    // ── 查询的是本机自身？lwIP 不回环多播给自己，直接返回 WiFi IP ──
    if (strcmp(query_name, MDNS_LOCAL_HOSTNAME) == 0) {
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (netif) {
            esp_netif_ip_info_t ip_info;
            if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK && ip_info.ip.addr != 0) {
                uint8_t *b = (uint8_t *)&ip_info.ip.addr;
                snprintf(ip_str, ip_str_len, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
                ESP_LOGI(TAG, "Local hostname '%s' -> WiFi IP: %s", query_name, ip_str);
                return ESP_OK;
            }
        }
    }

    // ── mDNS 查询 ──
    esp_ip4_addr_t addr;
    esp_err_t err = mdns_query_a(query_name, timeout_ms, &addr);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mdns_query_a(%s) failed: %s", query_name, esp_err_to_name(err));
        return err;
    }

    struct in_addr in = { .s_addr = addr.addr };
    const char *str = inet_ntoa(in);
    if (!str) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    strlcpy(ip_str, str, ip_str_len);
    ESP_LOGI(TAG, "Resolved %s -> %s", query_name, ip_str);
    return ESP_OK;
}

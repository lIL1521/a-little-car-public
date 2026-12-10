#include "./connect.h"

// void ap_setup() {
//   //esp_wifi_set_ps(WIFI_PS_NONE); // 禁止 WiFi 省电模式，保持连接稳定
//   WiFi.setSleep(false);
//   WiFi.mode(WIFI_AP_STA);
//   WiFi.softAP(AP_SSID, AP_PASSWORD);
// }
// 上述为原始AP发送方式，依赖wifi库，也是因为资源问题，暂时停止维护


void native_wifi_ap_init() {
    esp_netif_init();
    esp_event_loop_create_default();

    esp_netif_t* ap_netif = esp_netif_create_default_wifi_ap();
    if (ap_netif == nullptr) {
        Serial.println("[Native WiFi] create AP netif failed");
        return;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    wifi_config_t wifi_config = {};
    strcpy((char*)wifi_config.ap.ssid, AP_SSID);
    strcpy((char*)wifi_config.ap.password, AP_PASSWORD);
    wifi_config.ap.ssid_len = strlen(AP_SSID);
    wifi_config.ap.channel = 7;
    wifi_config.ap.max_connection = 4;        
    wifi_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wifi_config.ap.beacon_interval = 100;

    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &wifi_config);
    esp_wifi_start();

    esp_netif_ip_info_t ip;
    IP4_ADDR(&ip.ip, 192, 168, 4, 1);
    IP4_ADDR(&ip.gw, 192, 168, 4, 1);
    IP4_ADDR(&ip.netmask, 255, 255, 255, 0);
    esp_netif_dhcps_stop(ap_netif);
    esp_netif_set_ip_info(ap_netif, &ip);
    esp_netif_dhcps_start(ap_netif);

    Serial.println("[Native WiFi] AP started, DHCP ready");
}
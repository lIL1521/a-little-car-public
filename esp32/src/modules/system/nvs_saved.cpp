#include "system.h"
#include "connect.h"
#include <Preferences.h>

/* ---------- NVS 命名空间 ---------- */
#define NVS_NAMESPACE "mqtt_creds"

/* ---------- 将 MQTT 凭证保存到 NVS（断电不丢失） ---------- */
void pair_mqtt_nvs_save(void)
{
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {  // false = 读写模式
        Serial.println("[NVS] Failed to open namespace for writing");
        return;
    }
    prefs.putString("client_id", g_mqtt_client_id);
    prefs.putString("password",  g_mqtt_password);
    prefs.putString("broker",    g_mqtt_broker);
    prefs.putString("server",    g_serverName);
    prefs.putUShort("port",      g_serverPort);
    prefs.end();
    Serial.printf("[NVS] MQTT credentials saved: client_id=%s, broker=%s\n",
                  g_mqtt_client_id, g_mqtt_broker);
}

/* ---------- 从 NVS 加载 MQTT 凭证 ---------- */
void pair_mqtt_nvs_load(void)
{
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {  // true = 只读模式
        Serial.println("[NVS] Failed to open namespace for reading");
        return;
    }
    String val;

    val = prefs.getString("client_id", "");
    if (val.length() > 0) {
        strlcpy(g_mqtt_client_id, val.c_str(), sizeof(g_mqtt_client_id));
    }

    val = prefs.getString("password", "");
    if (val.length() > 0) {
        strlcpy(g_mqtt_password, val.c_str(), sizeof(g_mqtt_password));
    }

    val = prefs.getString("broker", "");
    if (val.length() > 0) {
        // 检查是否包含 localhost 或 127.0.0.1（服务端下发的默认地址，不可达）
        // 注意：不清除 NVS 中的值，因为配对流程（cTW5）需要它做 MQTT 连通性测试。
        // 运行时的地址替换由 mqc_handle_disconnected() 处理。
        if (val.indexOf("localhost") >= 0 || val.indexOf("127.0.0.1") >= 0) {
            Serial.printf("[NVS] Broker '%s' contains localhost/127.0.0.1, will be redirected at runtime.\n", val.c_str());
        }
        strlcpy(g_mqtt_broker, val.c_str(), sizeof(g_mqtt_broker));
    }

    val = prefs.getString("server", "");
    if (val.length() > 0) {
        strlcpy(g_serverName, val.c_str(), sizeof(g_serverName));
    }

    g_serverPort = prefs.getUShort("port", 0);

    prefs.end();

    if (g_mqtt_client_id[0] != '\0') {
        Serial.printf("[NVS] MQTT credentials loaded: client_id=%s, broker=%s\n",
                      g_mqtt_client_id, g_mqtt_broker);
    }
}

/* ================================================================ */
/*  iPhone 传感器配置 NVS（统一入口，消除各模块重复 Preferences）    */
/* ================================================================ */

#define NVS_NS_SENSOR "iphone_sensor"

void pair_nvs_save_sensor(const char *ip, uint16_t port)
{
    if (!ip) return;
    Preferences prefs;
    if (!prefs.begin(NVS_NS_SENSOR, false)) {
        Serial.println("[NVS] Sensor: open (write) failed.");
        return;
    }
    prefs.putString("server_ip", ip);
    prefs.putUShort("server_port", port);
    prefs.end();
    Serial.printf("[NVS] Sensor config saved: %s:%u\n", ip, port);
}

void pair_nvs_load_sensor(char *ip, size_t ip_size, uint16_t *port)
{
    if (!ip || ip_size == 0) return;
    Preferences prefs;
    if (!prefs.begin(NVS_NS_SENSOR, true)) {
        Serial.println("[NVS] Sensor: open (read) failed.");
        return;
    }
    String val = prefs.getString("server_ip", "");
    strlcpy(ip, val.c_str(), ip_size);
    if (port) {
        *port = prefs.getUShort("server_port", 5678);
    }
    prefs.end();
    Serial.printf("[NVS] Sensor config loaded: %s:%u\n", ip, port ? *port : 0);
}

/* ================================================================ */
/*  mDNS 访问配置 NVS（cTW9 保存的 .local 域名 + 端口）             */
/* ================================================================ */

#define NVS_NS_MDNS_ACCESS "mdns_access"

void pair_nvs_save_mdns_access(const char *host, uint16_t port)
{
    if (!host || strlen(host) == 0) return;
    Preferences prefs;
    if (!prefs.begin(NVS_NS_MDNS_ACCESS, false)) {
        Serial.println("[NVS] mdns_access: open (write) failed.");
        return;
    }
    prefs.putString("host", host);
    prefs.putUShort("port", port);
    prefs.end();
    Serial.printf("[NVS] mdns_access saved: %s:%u\n", host, port);
}

void pair_nvs_load_mdns_access(char *host, size_t host_size, uint16_t *port)
{
    if (!host || host_size == 0) return;
    host[0] = '\0';
    if (port) *port = 0;
    Preferences prefs;
    if (!prefs.begin(NVS_NS_MDNS_ACCESS, true)) {
        Serial.println("[NVS] mdns_access: open (read) failed.");
        return;
    }
    String val = prefs.getString("host", "");
    strlcpy(host, val.c_str(), host_size);
    if (port) {
        *port = prefs.getUShort("port", 0);
    }
    prefs.end();
    if (host[0] != '\0') {
        Serial.printf("[NVS] mdns_access loaded: %s:%u\n", host, port ? *port : 0);
    }
}

/* ================================================================ */
/*  WiFi 凭证 NVS 存储                                               */
/* ================================================================ */

#define NVS_NS_WIFI "wifi_creds"

void pair_wifi_nvs_save(void)
{
    Preferences prefs;
    if (!prefs.begin(NVS_NS_WIFI, false)) {
        Serial.println("[NVS] WiFi: open (write) failed.");
        return;
    }
    prefs.putString("ssid", ssid);
    prefs.putString("password", password);
    prefs.end();
    Serial.printf("[NVS] WiFi credentials saved: SSID=\"%s\"\n", ssid);
}

void pair_wifi_nvs_load(void)
{
    Preferences prefs;
    if (!prefs.begin(NVS_NS_WIFI, true)) {
        Serial.println("[NVS] WiFi: open (read) failed.");
        return;
    }
    String val = prefs.getString("ssid", "");
    if (val.length() > 0) {
        strlcpy(ssid, val.c_str(), sizeof(ssid));
    }
    val = prefs.getString("password", "");
    if (val.length() > 0) {
        strlcpy(password, val.c_str(), sizeof(password));
    }
    prefs.end();
    if (ssid[0] != '\0') {
        Serial.printf("[NVS] WiFi credentials loaded: SSID=\"%s\"\n", ssid);
    }
}

/* ---------- 公开初始化：在系统启动时加载 NVS 凭证 ---------- */
void pair_nvs_init(void)
{
    pair_mqtt_nvs_load();
}

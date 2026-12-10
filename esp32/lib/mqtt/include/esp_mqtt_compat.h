/*
 * esp_mqtt_compat.h — 兼容层
 *
 * ESP-MQTT 新版本 (lib/esp-mqtt) 依赖较新 ESP-IDF 中定义的常量，
 * 在 Arduino 框架 (旧版 ESP-IDF) 中缺失。此文件提供向前兼容定义。
 */
#ifndef ESP_MQTT_COMPAT_H
#define ESP_MQTT_COMPAT_H

/* --- esp_transport 缺失错误码 --- */
#ifndef ERR_TCP_TRANSPORT_CONNECTION_TIMEOUT
/* 旧版 esp_transport_read() 在超时时返回 0 */
#define ERR_TCP_TRANSPORT_CONNECTION_TIMEOUT  0
#endif

#ifndef ERR_TCP_TRANSPORT_CONNECTION_CLOSED_BY_FIN
/* 旧版无此错误码，使用一个不与实际 errno 冲突的负值 */
#define ERR_TCP_TRANSPORT_CONNECTION_CLOSED_BY_FIN  (-1000)
#endif

#endif /* ESP_MQTT_COMPAT_H */

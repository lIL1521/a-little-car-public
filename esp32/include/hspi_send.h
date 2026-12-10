#ifndef HSPI_SEND_H
#define HSPI_SEND_H

#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 发送传感器原始数据（带 "SR" 属性前缀）到 STM32
 *
 * 将原始数据包装为 [S][R][raw_data] 格式，通过 HSPI 发送。
 * 内置 60Hz 速率限制（FreeRTOS 时间戳），超过时静默丢弃。
 *
 * @param data 原始数据指针
 * @param len  数据长度
 * @return esp_err_t
 */
esp_err_t hspi_send_raw(const uint8_t *data, size_t len);

/**
 * @brief 查询 HSPI send 模块是否就绪
 */
bool hspi_send_is_ready(void);

#ifdef __cplusplus
}
#endif

#endif // HSPI_SEND_H

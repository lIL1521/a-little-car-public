#ifndef MDNS_RESOLVER_H
#define MDNS_RESOLVER_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  解析 mDNS 主机名为 IPv4 地址字符串
 *
 * 对 "yangguangdeiPhone.local" 这类 .local 主机名发起 mDNS 查询，
 * 获取对应的 IPv4 地址并以点分十进制字符串形式写入 ip_str。
 *
 * @param  hostname   待解析的主机名（可带 .local 后缀）
 * @param  timeout_ms 查询超时（毫秒），建议 ≥3000
 * @param  ip_str     输出缓冲区，存放点分十进制 IP
 * @param  ip_str_len 输出缓冲区大小（至少 16 字节）
 * @return ESP_OK 成功；ESP_ERR_INVALID_STATE mDNS 未运行；
 *         ESP_ERR_NOT_FOUND 未查到；或其他 esp_err_t 错误码
 */
esp_err_t mdns_resolve_host(const char *hostname, uint32_t timeout_ms,
                            char *ip_str, size_t ip_str_len);

#ifdef __cplusplus
}
#endif

#endif /* MDNS_RESOLVER_H */

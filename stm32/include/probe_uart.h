#ifndef __PROBE_UART_H
#define __PROBE_UART_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  UART 探针 — 将 UART1 协议包实时输出到 USB 串口 (Log)
 * @note   默认关闭，通过 probe_uart_set_enable(true) 开启。
 *         RX 包显示为 "[UART RX] cmd=0xNN len=N data=..."
 *         TX 包显示为 "[UART TX] cmd=0xNN len=N data=..."
 *         心跳包特殊显示为 "[UART HB] rx/tx len=N, ack=..."
 */

void probe_uart_init(void);
void probe_uart_set_enable(bool en);
bool probe_uart_is_enabled(void);

void probe_uart_rx_packet(uint8_t cmd, uint8_t len, const uint8_t *data);
void probe_uart_tx_packet(uint8_t cmd, uint8_t len, const uint8_t *data);

#ifdef __cplusplus
}
#endif

#endif /* __PROBE_UART_H */

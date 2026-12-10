#include "io.h"
#include "hspi.h"
#include <stdlib.h>

#define CMD_HEARTBEAT  0x01
// --- 补充定义：状态机状态 ---
typedef enum {
    STATE_IDLE = 0,
    STATE_HEADER1,
    STATE_HEADER2,
    STATE_LEN,
    STATE_DATA,
    STATE_CHECKSUM
} ParseState_t;

// 这里的帧头需与 STM32 定义一致
#define PROTO_HEADER1 0xAA
#define PROTO_HEADER2 0x55

// --- 补充静态变量 ---
static ParseState_t rx_state = STATE_IDLE;
static uint8_t rx_buffer[TX_BUFFER_SIZE]; // 接收数据缓存
static uint8_t rx_index = 0;
static uint8_t rx_len_tmp = 0;
static uint8_t rx_checksum_calc = 0;
static volatile uint32_t g_last_heartbeat_tick = 0;
static volatile uint32_t g_heartbeat_rx_count = 0;
static volatile uint32_t g_prev_heartbeat_tick = 0;
static volatile uint32_t g_last_heartbeat_interval_ms = 0;

// --- 补充函数：字节解析状态机 (移植自 STM32) ---
static bool Protocol_ParseByte(uint8_t byte, Protocol_Packet_t *packet)
{
    switch (rx_state)
    {
    case STATE_IDLE:
        if (byte == PROTO_HEADER1) rx_state = STATE_HEADER1;
        break;

    case STATE_HEADER1:
        if (byte == PROTO_HEADER2) rx_state = STATE_HEADER2;
        else rx_state = STATE_IDLE; 
        break;

    case STATE_HEADER2:
        rx_len_tmp = byte;
        // 防止缓冲区溢出 (TX_BUFFER_SIZE 应大于最大数据长)
        if (rx_len_tmp > (TX_BUFFER_SIZE - 5)) rx_state = STATE_IDLE; 
        else {
            rx_checksum_calc = byte; // 开始计算校验和
            rx_state = STATE_LEN;
        }
        break;

    case STATE_LEN:
        packet->cmd = byte;
        rx_checksum_calc += byte; 
        rx_index = 0;
        // 长度字段包含命令字，所以数据载荷长度 = rx_len_tmp - 1
        if (rx_len_tmp > 1) rx_state = STATE_DATA; 
        else rx_state = STATE_CHECKSUM; 
        break;

    case STATE_DATA:
        packet->data[rx_index++] = byte;
        rx_checksum_calc += byte;
        if (rx_index >= (rx_len_tmp - 1))
        {
            rx_state = STATE_CHECKSUM;
        }
        break;

    case STATE_CHECKSUM:
        rx_state = STATE_IDLE; 
        if (byte == rx_checksum_calc) // 校验成功
        {
            packet->len = rx_len_tmp - 1;
            packet->is_valid = true; // 需确保结构体有此成员
            return true; 
        }
        break;

    default:
        rx_state = STATE_IDLE;
        break;
    }
    return false;
}

/**
 * @brief 接收处理函数 (包含解析与心跳回复)
 * @note 应在任务中循环调用
 */
void io_ProcessRxData(void) {
    uint8_t byte;
    int len = 0;

    // 单次调用尽可能处理完当前 UART 缓冲，避免字节堆积。
    while ((len = uart_read_bytes(UART_NUM_STM32, &byte, 1, 0)) > 0) {
        g_last_rx_tick = (uint32_t)(esp_timer_get_time() / 1000ULL);
        Uart_Connected_Flag = 1;
        if (Protocol_ParseByte(byte, &g_rx_packet)) {
            printf("[UART RX] cmd=0x%02X len=%u data=",
                   (unsigned int)g_rx_packet.cmd,
                   (unsigned int)g_rx_packet.len);
            for (uint16_t i = 0; i < g_rx_packet.len; i++) {
                printf("%02X", (unsigned int)g_rx_packet.data[i]);
                if (i + 1U < g_rx_packet.len) {
                    printf(" ");
                }
            }
            printf("\n");

            if (g_rx_packet.cmd == CMD_HEARTBEAT) {
                static uint32_t s_last_hb_log_tick = 0;
                uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
                bool is_hb_ack = (g_rx_packet.len >= 2U &&
                                  g_rx_packet.data[0] == 0x00U &&
                                  g_rx_packet.data[1] == 0x00U);

                if (g_last_heartbeat_tick != 0U) {
                    g_last_heartbeat_interval_ms = now_ms - g_last_heartbeat_tick;
                }
                g_prev_heartbeat_tick = g_last_heartbeat_tick;
                g_last_heartbeat_tick = now_ms;
                g_heartbeat_rx_count++;

                // 仅对非 ACK 心跳进行应答，防止双方互相应答导致刷屏。
                if (!is_hb_ack) {
                    uint8_t resp_payload[2] = {0x00, 0x00};
                    io_SendPacket_Min(CMD_HEARTBEAT, resp_payload, 2);
                    if (io_send_mutex != NULL) {
                        if (xSemaphoreTake(io_send_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                            io_SendPacket_Min(CMD_HEARTBEAT, resp_payload, 2);
                            xSemaphoreGive(io_send_mutex);
                        }
                    } else {
                        io_SendPacket_Min(CMD_HEARTBEAT, resp_payload, 2);
                    }
                }

                // 心跳日志限频为 1 秒一次，避免串口日志刷屏。
                if ((now_ms - s_last_hb_log_tick) >= 1000U) {
                    printf("[UART HB] rx len=%u, ack=%u\n",
                           (unsigned int)g_rx_packet.len,
                           (unsigned int)is_hb_ack);
                    s_last_hb_log_tick = now_ms;
                }
            }
            else if (g_rx_packet.cmd == CMD_TIME_REQ) {
                TimeSync_OnStm32TimeRequest(g_rx_packet.cmd, g_rx_packet.data, g_rx_packet.len);
            }
            else if (g_rx_packet.cmd == CMD_TIME_DATA) {
                if (g_rx_packet.len > 2U && g_rx_packet.data[0] == 'T' && g_rx_packet.data[1] == ':') {
                    uint32_t ts = (uint32_t)strtoul((const char *)&g_rx_packet.data[2], NULL, 10);
                    TimeSync_OnStm32Timestamp(ts);
                }
            }
            
            else if (g_rx_packet.cmd == CMD_SPI_TEST) {
                printf("[UART RX] CMD_SPI_TEST '%s' received, starting SPI test\n", (const char *)g_rx_packet.data);
#if HSPI_TEST_ENABLE
                spi_test_start();
#endif
            }

            // 5. 处理其他命令 (如果有)
            // else if (g_rx_packet.cmd == CMD_XXX) { ... }
        }
    }
}

void io_HeartbeatLoopProbe(void)
{
    static uint32_t s_last_probe_log_tick = 0;

    // 避免在 UART 未初始化时轮询导致无意义错误输出。
    if (!uart_is_driver_installed(UART_NUM_STM32)) {
        return;
    }

    io_ProcessRxData();

    // ★ now_ms 必须在 io_ProcessRxData 之后读取，否则若处理中更新了
    //   g_last_heartbeat_tick，减法会因 now_ms 更旧而回绕为 UINT32_MAX
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);

    if ((now_ms - s_last_probe_log_tick) < 1000U) {
        return;
    }
    s_last_probe_log_tick = now_ms;

    if (g_last_heartbeat_tick != 0U && (now_ms - g_last_heartbeat_tick) <= UART_LINK_TIMEOUT_MS) {
         printf("[HB CHECK] alive, count=%lu, last=%lums ago, interval=%lums\n",
               (unsigned long)g_heartbeat_rx_count,
             (unsigned long)(now_ms - g_last_heartbeat_tick),
             (unsigned long)g_last_heartbeat_interval_ms);
    } else {
        //  printf("[HB CHECK] waiting heartbeat, count=%lu, last_age=%lums, prev_tick=%lu\n",
        //      (unsigned long)g_heartbeat_rx_count,
        //      (unsigned long)((g_last_heartbeat_tick == 0U) ? 0U : (now_ms - g_last_heartbeat_tick)),
        //      (unsigned long)g_prev_heartbeat_tick);
        return;
    }
}
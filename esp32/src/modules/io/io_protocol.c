#include "io.h" 

typedef enum {
    IO_STATUS_OK = 0,
    IO_STATUS_ERROR
} IO_Status_t;

Protocol_Packet_t g_rx_packet = {0};
static uint8_t tx_buffer[TX_BUFFER_SIZE];

volatile uint32_t g_last_rx_tick = 0;
volatile uint8_t Uart_Connected_Flag = 0;

static uint8_t protocol_calc_checksum(const uint8_t *data, uint16_t len)
{
    uint32_t sum = 0;
    for (uint16_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return (uint8_t)(sum & 0xFF);
}

void Protocol_Pack(uint8_t cmd, const uint8_t *payload, uint16_t len, uint8_t *out_buf, uint16_t *out_len)
{
    // 帧格式: AA 55 LEN CMD PAYLOAD... CHECKSUM
    // LEN = CMD(1) + PAYLOAD(len)
    const uint16_t max_payload = TX_BUFFER_SIZE - 5;
    if (len > max_payload) {
        len = max_payload;
    }

    out_buf[0] = FRAME_HEADER1;
    out_buf[1] = FRAME_HEADER2;
    out_buf[2] = (uint8_t)(1 + len);
    out_buf[3] = cmd;

    if (len > 0 && payload != NULL) {
        memcpy(&out_buf[4], payload, len);
    }

    out_buf[4 + len] = protocol_calc_checksum(&out_buf[2], (uint16_t)(2 + len));
    *out_len = (uint16_t)(5 + len);
}

static inline uint32_t io_get_tick_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

/**
 * @brief 清空发送缓冲区
 * @note
 */
void IO_FlushTxDmaBuffer(void) {
    uart_wait_tx_done(UART_NUM_STM32, pdMS_TO_TICKS(100));
}

/**
 * @brief 清空接收缓冲区
 * @note 清除 UART 驱动内部的 RX 缓冲
 */
void IO_FlushRxDmaBuffer(void) {
    uart_flush_input(UART_NUM_STM32);
}
/**
 * @brief 更新串口链路状态
 * @note 保持原逻辑：超时断连
 */
void io_UpdateUartLinkState(void)
{
    if (Uart_Connected_Flag == 0)
    {
        return;
    }

    uint32_t current_tick = io_get_tick_ms();

    if ((current_tick - g_last_rx_tick) > UART_LINK_TIMEOUT_MS)
    {
        Uart_Connected_Flag = 0;
    }
}

/**
 * @brief 发送数据缓冲区 (ESP-IDF 高效版)
 * @retai 保留原有逻辑：支持连接检查、断连时丢包
 */
IO_Status_t io_SendBuffer(const uint8_t *data, uint16_t len)
{
    // 边界检查
    if (len == 0 || data == NULL) return IO_STATUS_ERROR;

    // 更新状态
    io_UpdateUartLinkState();

    // 原逻辑：如果未连接，丢弃数据包并清空缓冲
    if (Uart_Connected_Flag == 0)
    {
        IO_FlushTxDmaBuffer();
        IO_FlushRxDmaBuffer();
        return IO_STATUS_OK; // 保持原定义：断连时返回 OK (丢包成功)
    }

    int bytes_sent = uart_write_bytes(UART_NUM_STM32, (const char *)data, len);
    
    if (bytes_sent != len) {
        return IO_STATUS_ERROR;
    }

    return IO_STATUS_OK;
}

/**
 * @brief 发送数据包
 * @note 逻辑保持不变
 */
IO_Status_t io_SendPacket(uint8_t cmd, const uint8_t *payload, uint16_t len)
{
    uint16_t frame_len = 0;
    
    // 1. 打包数据
    Protocol_Pack(cmd, payload, len, tx_buffer, &frame_len);
    
    // 2. 调用底层发送
    return io_SendBuffer(tx_buffer, frame_len);
}

/**
 * @brief 对外最小调用封装，便于在发送模块直接复用 protocol 发送链路
 */
int io_SendPacket_Min(uint8_t cmd, const uint8_t *payload, uint16_t len)
{
    return (int)io_SendPacket(cmd, payload, len);
}

/**
 * @brief 串口链路监控任务
 * @param pvParameters 任务参数
 */
void Task_UartLinkMonitor(void *pvParameters) {
    (void)pvParameters;
    
    for (;;) {
        io_ProcessRxData(); 
        io_UpdateUartLinkState();
        vTaskDelay(pdMS_TO_TICKS(10)); 
    }
}
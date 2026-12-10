#include "stdio.h"
#include "io.h"
#include "string.h"
#include "led_pwm.h"
#include "probe_uart.h"

#define TX_BUFFER_SIZE 64
#define UART_LINK_TIMEOUT_MS 3000U

Protocol_Packet_t g_rx_packet = {0};
uint32_t g_last_rx_tick = 0;

void io_UpdateUartLinkState(void);

/**
  * @brief 发送数据缓冲区 (支持多字节)
  */
IO_Status_t io_SendBuffer(const uint8_t *data, uint16_t len)
{
    if ((data == NULL) || (len == 0))
    {
        return IO_STATUS_ERROR;
    }

    // 真正异步：拷贝到内部发送队列并触发DMA，不等待发送完成
    return IO_Transmit_Async(data, len);
}

/**
  * @brief 发送数据包
  * @note  修改点：允许心跳包在未连接状态下发送，以建立连接
  */
IO_Status_t io_SendPacket(uint8_t cmd, const uint8_t *payload, uint16_t len)
{
    uint16_t frame_len = 0;
    uint8_t frame_buf[TX_BUFFER_SIZE] = {0};

    // 1. 更新连接状态
    io_UpdateUartLinkState();

    // 2. 非心跳包受连接状态限制
    if ((cmd != CMD_HEARTBEAT) && (Uart_Connected_Flag == 0)) {
        return IO_STATUS_OK;
    }
    // 3. 打包数据
    Protocol_Pack(cmd, payload, len, frame_buf, &frame_len);
    // 3.5 探针输出
    probe_uart_tx_packet(cmd, len, payload);
    // 4. 调用底层发送
    return io_SendBuffer(frame_buf, frame_len);
}

void io_UpdateUartLinkState(void)
{
    if (Uart_Connected_Flag == 0)
    {
        // 断开连接：每隔3秒一次短闪，直到重新连接
        static uint32_t last_flash = 0;
        uint32_t now = HAL_GetTick();
        if (now - last_flash >= 3000) {
            last_flash = now;
            triggerDiagPulse(1);
        }
        return;
    }

    if ((HAL_GetTick() - g_last_rx_tick) > UART_LINK_TIMEOUT_MS)
    {
        Uart_Connected_Flag = 0;
        led_setDisconnected();
        triggerDiagPulse(3);
    }
}
#include "io.h"
#include "spi.h"
#include "timesync.h"
#include "led_pwm.h"
#include "probe_uart.h"
#include "swo.h"

#include <stdlib.h>
#include <string.h>

static void io_DispatchPacket(Protocol_Packet_t *pkt);

static bool io_ParseTimePayload(const uint8_t *data, uint8_t len, uint32_t *out_ts)
{
    if ((data == NULL) || (out_ts == NULL) || (len < 3))
    {
        return false;
    }
    if ((data[0] != 'T') || (data[1] != ':'))
    {
        return false;
    }

    char ts_buf[MAX_DATA_LEN + 1] = {0};
    uint8_t copy_len = len;
    if (copy_len > MAX_DATA_LEN)
    {
        copy_len = MAX_DATA_LEN;
    }
    memcpy(ts_buf, data, copy_len);

    // 兼容尾部换行/空白/结束符
    while (copy_len > 2)
    {
        char tail = ts_buf[copy_len - 1];
        if ((tail == '\r') || (tail == '\n') || (tail == ' ') || (tail == '\t') || (tail == '\0'))
        {
            ts_buf[copy_len - 1] = '\0';
            copy_len--;
            continue;
        }
        break;
    }

    char *end_ptr = NULL;
    unsigned long parsed = strtoul(&ts_buf[2], &end_ptr, 10);
    if (end_ptr == &ts_buf[2])
    {
        return false;
    }
    while ((*end_ptr == ' ') || (*end_ptr == '\t') || (*end_ptr == '\r') || (*end_ptr == '\n'))
    {
        end_ptr++;
    }
    if (*end_ptr != '\0')
    {
        return false;
    }

    *out_ts = (uint32_t)parsed;
    return true;
}

/**
  * @brief 读取接收到的数据 (非阻塞)
  */
bool io_ReadByte(uint8_t *pData)
{
    if (IO_HasNewData())
    {
        *pData = IO_GetRxData();
        g_last_rx_tick = HAL_GetTick();
        if (Uart_Connected_Flag == 0) {
            // 之前断开，现在收到数据 → 重新连接，恢复慢闪
            triggerSlowBlink();
        }
        Uart_Connected_Flag = 1;
        return true;
    }

    io_UpdateUartLinkState();
    return false;
}

/**
  * @brief 接收数据处理入口 (状态机)
  */
void io_RxHandler(void)
{
    uint8_t byte;
    uint16_t budget = 0;
    
    while(io_ReadByte(&byte) && (budget < IO_RX_BUDGET_PER_LOOP))
    {
        budget++;
        if (Protocol_ParseByte(byte, &g_rx_packet))
        {
            probe_uart_rx_packet(g_rx_packet.cmd, g_rx_packet.length, g_rx_packet.data);
            io_DispatchPacket(&g_rx_packet);
        }
    }
}

/**
  * @brief 数据分发函数 (业务处理)
  */
static void io_DispatchPacket(Protocol_Packet_t *pkt)
{
    if (!pkt->is_valid) return;

    switch (pkt->cmd)
    {
        case CMD_HEARTBEAT:
        {
            bool is_ack = (pkt->length == 2) && (pkt->data[0] == 0x00) && (pkt->data[1] == 0x00);
            if (!is_ack)
            {
                uint8_t ack_payload[2] = {0x00, 0x00};
                io_SendPacket(CMD_HEARTBEAT, ack_payload, 2);
            }
            break;
        }

        case CMD_RESET:
        {
            //系统重置指令
            NVIC_SystemReset();
            break;
        }

        case CMD_LED_CTRL:
        {
            // 呼吸包：LED1 进入慢闪模式（1秒间隔）
            // 按键按下时快闪优先，结束后自动恢复慢闪
            triggerSlowBlink();
            break;
        }

        
        case CMD_TIME_REQ:
            triggerDiagPulse(2);
            TimeSync_OnTimeRequest((pkt->length >= 1U) ? pkt->data[0] : 0U);
            break;

        case CMD_TIME_DATA:
        {
            triggerDiagPulse(2);
            uint32_t peer_ts = 0;
            if (io_ParseTimePayload(pkt->data, pkt->length, &peer_ts))
            {
                TimeSync_OnTimeData(peer_ts);
            }
            break;
        }
            
        case CMD_MOVE:
            /* 移动控制指令: 转交 uart_control 拆解任务做载荷解析 + 全局赋值 */
            uart_control_submit(pkt);
            break;

        case CMD_SPI_TEST:
            LOG_PRINTF("[UART] CMD_SPI_TEST '%.*s' received, starting SPI test\n",
                       (int)pkt->length, (const char *)pkt->data);
            spi_test_start();
            break;

        default:
            // 未知命令，不做处理
            break;
    }
}
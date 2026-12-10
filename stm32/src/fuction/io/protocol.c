#include "io.h"
#include "led_pwm.h"

// 内部静态变量，用于状态机保存上下文
static ParseState_t rx_state = STATE_IDLE;
static uint8_t rx_buffer[MAX_DATA_LEN]; // 数据缓冲区
static uint8_t rx_index = 0;            // 当前接收索引
static uint8_t rx_len_tmp = 0;          // 暂存长度
static uint8_t rx_checksum_calc = 0;    // 计算中的校验和

/**
  * @brief  计算校验和
  * @note   采用简单的累加和取低8位
  */
uint8_t Protocol_CalcChecksum(const uint8_t *data, uint16_t len)
{
    uint32_t sum = 0;
    for (uint16_t i = 0; i < len; i++)
    {
        sum += data[i];
    }
    return (uint8_t)(sum & 0xFF);
}

/**
  * @brief  数据打包函数
  * @param  cmd: 命令字
  * @param  payload: 数据载荷数组
  * @param  len: 载荷长度
  * @param  out_buf: 输出缓冲区，存放打包好的整帧数据
  * @param  out_len: 输出数据的总长度
  */
void Protocol_Pack(uint8_t cmd, const uint8_t *payload, uint16_t len, uint8_t *out_buf, uint16_t *out_len)
{
    if (len > MAX_DATA_LEN) len = MAX_DATA_LEN; // 安全截断

    // 1. 填充帧头
    out_buf[0] = FRAME_HEADER1;
    out_buf[1] = FRAME_HEADER2;

    // 2. 填充长度 (长度 = 命令字(1) + 数据载荷
    out_buf[2] = 1 + len;

    // 3. 填充命令字
    out_buf[3] = cmd;

    // 4. 填充数据
    if (len > 0 && payload != NULL)
    {
        for (uint16_t i = 0; i < len; i++)
        {
            out_buf[4 + i] = payload[i];
        }
    }

    // 5. 计算校验和 (从长度字节开始，到数据结束)
    // 对应索引: out_buf[2] 到 out_buf[3 + len]
    uint8_t checksum = Protocol_CalcChecksum(&out_buf[2], 1 + 1 + len); 
    
    // 6. 填充校验和
    out_buf[4 + len] = checksum;

    *out_len = 4 + len + 1; // 总长度 = 帧头(2) + 长度(1) + 命令(1) + 数据 + 校验(1)
}

/**
  * @brief  接收字节解析函数 (状态机)
  * @param  byte: 串口接收到的一个字节
  * @param  packet: 解析成功后输出的数据包指针
  * @retval true: 解析成功一帧数据; false: 正在接收或数据错误
  */
bool Protocol_ParseByte(uint8_t byte, Protocol_Packet_t *packet)
{
    switch (rx_state)
    {
    case STATE_IDLE:
        if (byte == FRAME_HEADER1) rx_state = STATE_HEADER1;
        break;

    case STATE_HEADER1:
        if (byte == FRAME_HEADER2) {
            rx_state = STATE_HEADER2;
        }
        else rx_state = STATE_IDLE; // 帧头错误，重置
        break;

    case STATE_HEADER2:
        rx_len_tmp = byte;
        if (rx_len_tmp > MAX_DATA_LEN + 1)
        {
            rx_state = STATE_IDLE; // 长度非法
        }
        else {
            rx_checksum_calc = byte; // 开始累加校验和
            rx_state = STATE_LEN;
        }
        break;

    case STATE_LEN:
        packet->cmd = byte;
        rx_checksum_calc += byte; // 累加命令字
        rx_index = 0;
        // 数据长度 = 总长度 - 1(命令字)
        if (rx_len_tmp > 1) rx_state = STATE_DATA; 
        else rx_state = STATE_CHECKSUM; // 无数据载荷，直接进校验
        break;

    case STATE_DATA:
        packet->data[rx_index++] = byte;
        rx_checksum_calc += byte; // 累加数据
        if (rx_index >= (rx_len_tmp - 1)) // 接收完指定长度的数据
        {
            rx_state = STATE_CHECKSUM;
        }
        break;

    case STATE_CHECKSUM:
        rx_state = STATE_IDLE; // 无论成功与否，都重置状态
        
        if (byte == rx_checksum_calc) // 校验匹配
        {
            packet->length = rx_len_tmp - 1;
            packet->is_valid = true;
            return true; // 【成功】返回 true
        }
        else
        {
            // 校验失败，可以选择在这里记录错误日志
            return false;
        }
        
    default:
        rx_state = STATE_IDLE;
        break;
    }
    return false;
}
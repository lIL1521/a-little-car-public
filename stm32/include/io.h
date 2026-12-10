#ifndef __IO_H
#define __IO_H

#include "stm32f4xx_hal.h"
#include <stdint.h>
#include <stdbool.h> 

#ifdef __cplusplus
extern "C" {
#endif

//数据校验部分
#define FRAME_HEADER1 0xAA
#define FRAME_HEADER2 0x55
#define MAX_DATA_LEN  32  // 最大数据载荷长度

// 解析结构体
typedef struct {
    uint8_t cmd;                          // 命令字
    uint8_t length;                       // 数据长度
    uint8_t data[MAX_DATA_LEN];           // 数据内容
    bool    is_valid;                     // 数据包是否有效
} Protocol_Packet_t;

extern volatile uint8_t Uart_RxData;
extern volatile uint8_t Uart_TxData;
extern volatile uint8_t Uart_Tx_RetryFlag;
extern volatile uint8_t System_Error_Flag;
extern volatile uint8_t Uart_Connected_Flag;

extern uint32_t g_last_rx_tick;
extern Protocol_Packet_t g_rx_packet;

typedef enum {
    IO_STATUS_OK = 0,
    IO_STATUS_ERROR
} IO_Status_t;

void IO_Init(void);
bool IO_Receive_Data(void);
bool IO_Transmit_Data(uint8_t retry_max);  
void IO_SetTxData(uint8_t data);
// 异步DMA发送：把数据拷贝到内部发送队列并触发DMA；不等待发送完成
IO_Status_t IO_Transmit_Async(const uint8_t *data, uint16_t len);
bool IO_HasNewData(void);
uint8_t IO_GetRxData(void);
void IO_FlushRxDmaBuffer(void);
void IO_FlushTxDmaBuffer(void);

void io_UpdateUartLinkState(void);

bool io_ReadByte(uint8_t *pData);
IO_Status_t io_SendBuffer(const uint8_t *data, uint16_t len);
IO_Status_t io_SendPacket(uint8_t cmd, const uint8_t *payload, uint16_t len);
void io_RxHandler(void);

#define UART_RX_BUF_SIZE 64
#define IO_RX_BUDGET_PER_LOOP 32

// 命令定义
#define CMD_HEARTBEAT 0x01 // 心跳包
#define CMD_LED_CTRL  0x02 // LED控制（呼吸包）
#define CMD_SENSOR    0x03 // 传感器数据
#define CMD_TIME_REQ  0x20 // 时间请求
#define CMD_TIME_DATA 0x21 // 时间数据
#define CMD_MOVE      0x22 // 移动控制指令
#define CMD_SPI_TEST  0x30 // SPI 测试指令
#define CMD_RESET     0xFF // 重置指令

#define TIME_REQ_MODE_ONLINE  0x01
#define TIME_REQ_MODE_OFFLINE 0x02

// 接收状态机状态
typedef enum {
    STATE_IDLE = 0,
    STATE_HEADER1,
    STATE_HEADER2,
    STATE_LEN,
    STATE_CMD,
    STATE_DATA,
    STATE_CHECKSUM
} ParseState_t;

// 函数声明
uint8_t Protocol_CalcChecksum(const uint8_t *data, uint16_t len);
void    Protocol_Pack(uint8_t cmd, const uint8_t *payload, uint16_t len, uint8_t *out_buf, uint16_t *out_len);
bool    Protocol_ParseByte(uint8_t byte, Protocol_Packet_t *packet);

#define UART_MOVE_PAYLOAD_LEN 16

/* 解析结果全局结构体: 布局与 16B 载荷一一对应, 供其它函数引用
 * 拆解时逐字段单浮点 memcpy 赋值 4 个子项 (见 uart_control.cpp);
 * 全局访问: g_uart_move.speed / speed_x / speed_y / steering */
typedef struct __attribute__((packed)) {
    float speed;     /*  0: 速度   */
    float speed_x;   /*  4: X 速度 */
    float speed_y;   /*  8: Y 速度 */
    float steering;  /* 12: 转向   */
} UartMoveData_t;    /* 共 16 字节 */

extern UartMoveData_t g_uart_move;

/* 最后一条有效 CMD_MOVE 的时刻 (HAL_GetTick); 0 = 上电后未收到过
 * 控制层据此判"上位机松手/停发" → duty=0 (见 motorcontrol.c mc_step) */
extern volatile uint32_t g_last_move_cmd_tick;

/* uart_control 调试日志开关 (见 uart_control.cpp; 1=启用, 0=禁用)
 * 默认走裸 printf; uart_control.cpp 内重定向到 Log.printf, 开关不变
 * 排查"y≈0.5 再推电机停": 临时置 1, 经 SWO 观察 MCU 实收 speed_y, 定位控制板/上位机侧 */
#define UART_CTRL_LOG_ENABLE 1
#if UART_CTRL_LOG_ENABLE
  #define UART_CTRL_LOGI(...)  printf("[UART_CTRL] " __VA_ARGS__)
#else
  #define UART_CTRL_LOGI(...)  ((void)0)
#endif

/* 启动/停止 FreeRTOS 拆解任务 (动态分配) */
void uart_control_start(void);
void uart_control_stop(void);

/* 由 UART 解析分发 (io_DispatchPacket) 触发: 有效 CMD_MOVE 包入拆解队列 */
void uart_control_submit(const Protocol_Packet_t *pkt);

#ifdef __cplusplus
}
#endif

#endif
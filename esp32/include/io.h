#ifndef IO_H
#define IO_H
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "sdkconfig.h"
#include "esp_timer.h"
#include "freertos/semphr.h"

#define TX_SIGNAL_PIN 4   // 发送握手信号
#define RX_SIGNAL_PIN 5   // 接收握手信号 (需短接 GPIO4-GPIO5)
#define TX_DATA_PIN 17    // 串口发送
#define RX_DATA_PIN 16    // 串口接收 (需短接 GPIO17-GPIO16)
// #define TX_DATA_PIN_STM32 26   
// #define RX_DATA_PIN_STM32 27   

#define TX_DATA_PIN_STM32 17
#define RX_DATA_PIN_STM32 16

#define UART_NUM UART_NUM_1
#define UART_NUM_STM32 UART_NUM_2

#define TX_BUFFER_SIZE 64
#define MAX_DATA_LEN TX_BUFFER_SIZE
#define FRAME_HEADER1 0xAA
#define FRAME_HEADER2 0x55
#define UART_LINK_TIMEOUT_MS 3000U

#define CMD_TIME_REQ 0x20
#define CMD_TIME_DATA 0x21
#define CMD_MOVE     0x22    /* 运动控制指令：4个float (speed, speed_x, speed_y, steering) */
#define CMD_SPI_TEST 0x30    /* SPI 测试指令 */

#define CMD_RESET 0xFF

// 协议包结构体
typedef struct {
    uint8_t cmd;
    uint8_t data[TX_BUFFER_SIZE];
    uint16_t len;
    bool is_valid;
} Protocol_Packet_t;

extern volatile uint32_t g_last_rx_tick;
extern volatile uint8_t Uart_Connected_Flag;
extern Protocol_Packet_t g_rx_packet;

extern SemaphoreHandle_t io_send_mutex;

#define BUF_SIZE (1024)

typedef struct {
    uint8_t buffer[1024]; // 数据缓冲区
    int data_len;         // 数据长度
    bool transfer_done;   // 传输完成标志
} SharedData_t;

// 全局共享变量在单一 .c 文件中定义，这里仅声明
extern SharedData_t shared_data;

#ifdef __cplusplus
extern "C" {
#endif

//void io_hardware_init(void);
void app_main_io_send(void);
void app_main_io_received(void);
void app_main1(void);

void io_hardware_init_stm32(void);
void app_main_io_send_stm32(void);
void app_main1_stm32(void);

int io_SendPacket_Min(uint8_t cmd, const uint8_t *payload, uint16_t len);
void io_ProcessRxData(void);
void io_HeartbeatLoopProbe(void);
void Task_UartLinkMonitor(void *pvParameters);
void io_test_usart1_start_raw_monitor(void);

void TimeSync_OnStm32TimeRequest(uint8_t cmd, const uint8_t *payload, uint16_t len);
void TimeSync_OnStm32Timestamp(uint32_t timestamp_sec);
void sendTimestampToStm32(void);

void io_send_data(uint8_t cmd, uint8_t *data, uint16_t len);


#ifdef __cplusplus
}
#endif

#endif
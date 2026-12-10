#ifndef __SPI_DRIVER_H
#define __SPI_DRIVER_H

#include <stdbool.h>
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "queue.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SPI_BUF_SIZE 1024  // 匹配 io.h 中 MAX_DATA_LEN

/* CS 引脚定义（软件 GPIO 控制，替代硬件 NSS，确保帧间拉高） */
#define SPI_CS_GPIO_PORT   GPIOB
#define SPI_CS_PIN         GPIO_PIN_12

/* ---- 链路健康状态 ---- */
typedef enum {
    SPI_LINK_HEALTHY  = 0,  // 正常通信
    SPI_LINK_DEGRADED = 1,  // 有失败，仍在重试
    SPI_LINK_DOWN     = 2,  // 连续失败超阈值，停止重试，等待外部恢复
} SpiLinkState_t;

/* ---- 传输状态码（区分具体故障类型）---- */
typedef enum {
    SPI_STATUS_OK             = 0,  // 传输成功
    SPI_STATUS_ERR_TIMEOUT    = 1,  // 超时（从机无响应 / 主机未发起时钟）
    SPI_STATUS_ERR_DMA        = 2,  // DMA 启动失败
    SPI_STATUS_ERR_LINK_DOWN  = 3,  // 链路已断开，请求被拒绝
    SPI_STATUS_ERR_QUEUE_FULL = 4,  // 发送队列满，入队失败
} SpiStatus_t;

/* SPI 角色枚举：半双工，同一时刻仅一个方向有效 */
typedef enum {
    SPI_ROLE_MASTER_RX = 0,  // 【默认】主机接收：STM32 为主机，接收从机数据
    SPI_ROLE_SLAVE_TX        // 从机发送：STM32 为从机，向主机发送数据
} SpiRole_t;

/* 完成回调：status 指示结果，rx_data 仅在 status==OK 时有效，调用者须立即拷贝 */
typedef void (*SpiCallback_t)(SpiStatus_t status, const uint8_t *rx_data, uint16_t len);

/* SPI 请求结构体 */
typedef struct {
    uint8_t       tx_data[SPI_BUF_SIZE];  // 待发送数据（master RX 时可填 dummy）
    uint16_t      len;                     // 传输字节数
    SpiRole_t     role;                    // 本次传输的角色
    SpiCallback_t rx_callback;            // 完成回调
    /* 内部使用：回调前将接收数据拷贝到此，避免 spi_rx_buf 被下个传输覆盖 */
    uint8_t       _rx_copy[SPI_BUF_SIZE];
} SpiRequest_t;

extern SPI_HandleTypeDef hspi2;
extern QueueHandle_t xSpiTxQueue;

void MX_SPI2_Init(void);
void MX_DMA_Init(void);

/* SPI 收发任务接口 */
void vSpiSendTask(void *pvParameters);
void vSpiMonTask(void *pvParameters);   /* 原 vSpiReceiveTask: 只监视链路状态, 不参与收发 */

/* ---- 运行时接口 ---- */

/* 切换 SPI 主/从角色（内部使用，通常由请求中的 role 字段自动驱动） */
void SPI_SetRole(SpiRole_t role);

/* 异步发送：将请求入队，不阻塞等待传输完成。
 * timeout — 队列满时的最大等待 tick 数；传 0 立即返回不阻塞。
 * 返回 SPI_STATUS_OK 表示入队成功，其他值表示失败。 */
SpiStatus_t SPI_SendAsync(const SpiRequest_t *req, TickType_t timeout);

/* 链路健康查询 */
SpiLinkState_t SPI_GetLinkState(void);
bool           SPI_IsLinkHealthy(void);

/* 外部恢复触发：应用层 / 看门狗检测到通信僵死后调用，重建 SPI 外设并复位链路状态 */
void           SPI_RequestRecovery(void);

void spi_received_start(void);
void spi_received_stop(void);

/* 发送数据：以 MASTER_RX 角色发送指定数据，通过 callback 返回接收结果 */
SpiStatus_t SPI_SendData(const uint8_t *data, uint16_t len, SpiCallback_t callback);

void spi_test_start(void);
void spi_test_stop(void);

/* ── 诊断日志开关: 1=开启, 0=关闭(改此处即可) ── */
#define GET_SPI_LOG_ENABLE 0

#if GET_SPI_LOG_ENABLE
  #include <stdio.h>
  #define GET_SPI_LOGI(...)  printf("[GET_SPI] " __VA_ARGS__)
#else
  #define GET_SPI_LOGI(...)  ((void)0)
#endif

/* ── 帧格式常量: 前 2 字节前缀 0x53 0x52 + 70 字节载荷 ── */
#define GET_SPI_PREFIX0      0x53
#define GET_SPI_PREFIX1      0x52
#define GET_SPI_PREFIX_LEN   2
#define GET_SPI_PAYLOAD_LEN  70
#define GET_SPI_FRAME_LEN    (GET_SPI_PREFIX_LEN + GET_SPI_PAYLOAD_LEN)  /* 72 */

/* ── 解析结果全局结构体: 布局与 70B 载荷一一对应, 供其它函数引用 ──
 * packed: 强制贴合线上非对齐布局(offset 1 起 float), 使单次 memcpy 即可整体赋值。
 * Cortex-M4 硬件支持非对齐字加载, 读取成员安全。 */
typedef struct __attribute__((packed)) {
    uint8_t  marker_imu;      /*  0: 原 imu_timestamp_ns  */
    float    accel[3];        /*  1: accel x,y,z         */
    float    gyro[3];         /* 13: gyro  x,y,z         */
    float    orientation[4];  /* 25: quat  x,y,z,w       */
    uint8_t  marker_gps;      /* 41: 原 gps_timestamp_ns */
    double   latitude;        /* 42 */
    double   longitude;       /* 50 */
    double   altitude;        /* 58 */
    int32_t  gps_status;      /* 66 */
} SpiSensorData_t;            /* 共 70 字节 */

extern SpiSensorData_t g_spi_sensor;

/* 启动/停止 FreeRTOS 拆解任务 (动态分配, 上限=整帧 72B) */
void get_spi_start(void);
void get_spi_stop(void);

/* 由 SPI 接收回调触发: 原始数据进拆解队列 */
void get_spi_submit(const uint8_t *data, uint16_t len);

#define IO_RX_STACK 256
#define SPI_TX_STACK 256  // SPI 发送任务：含链路监控+重试逻辑，栈用量增大
#define SPI_MON_STACK 128  // SPI 链路监视任务：只轮询/打印状态，栈用量小

static StackType_t s_io_rx_stack[IO_RX_STACK];
static StaticTask_t s_io_rx_tcb;
static StackType_t s_spi_tx_stack[SPI_TX_STACK];
static StaticTask_t s_spi_tx_tcb;
static StackType_t s_spi_mon_stack[SPI_MON_STACK];
static StaticTask_t s_spi_mon_tcb;

#ifdef __cplusplus
}
#endif

#endif /* __SPI_DRIVER_H */
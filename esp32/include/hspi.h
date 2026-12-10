#ifndef HSPI_H
#define HSPI_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

//注意：spi引脚插入一定仔细再仔细，配置同理，已经报废一个gpio19了
// SPI 引脚定义 (HSPI / SPI2_HOST 默认引脚，全 IO_MUX 直连，零 GPIO 矩阵延迟)
#define HSPI_MOSI_PIN   13
#define HSPI_MISO_PIN   12
#define HSPI_SCLK_PIN   14
#define HSPI_CS_PIN     15

// 数据就绪信号线引脚 (GPIO32: 项目中从未使用，无冲突)
#define HSPI_RDY_PIN    32   

// 单次最大传输字节数 (需与 STM32 端协商一致)
#define HSPI_MAX_TRANS_LEN  1024

// ── 运行时数据流监控开关 ──────────────────────────────────────
// 默认关闭，其他组件可设 spi_monitor = true 以启用 MOSI/MISO HEX 日志。
extern bool spi_monitor;

// ── SPI 数据流内容监控 ────────────────────────────────────────
// 启用后，每次事务完成时打印 MOSI (Master Out → Slave In) 和
// MISO (Slave Out → Master In) 的实际数据内容（HEX 格式），
// 用于协议调试与数据完整性分析。
#ifndef HSPI_DATA_MONITOR_ENABLE
#define HSPI_DATA_MONITOR_ENABLE 0
#endif

// ── 可选帧校验 ──────────────────────────────────────────────
// 启用后 HSPI 层验证 magic + checksum，仅将有效帧的 payload
// 分发给上层回调/RX 队列。关闭则透传裸数据。
// STM32 侧应使用 #define HSPI_FRAME_ENABLED 1 发送帧格式数据。
#ifndef HSPI_FRAME_CHECK_ENABLE
#define HSPI_FRAME_CHECK_ENABLE 0
#endif

// ── HSPI_TEST_ENABLE ─────────────────────────────────────────
// 启用后系统启动时自动运行 SPI 数据收发测试任务，用于验证链路。
// 该宏定义在 spi_test.h 中，亦可在此处或 build_flags 预先定义。
#ifndef HSPI_TEST_ENABLE
#define HSPI_TEST_ENABLE 0
#endif

// HSPI 帧格式（启用时，STM32 应以此格式发送）：
// ┌──────┬──────┬────────┬──────────┬──────────┐
// │0xAA  │0x55  │ LEN_H  │  LEN_L   │ PAYLOAD  │ CHKSUM  │
// │magic │magic │len[15:8]│ len[7:0] │ N bytes  │ XOR^    │
// └──────┴──────┴────────┴──────────┴──────────┘
// CHECKSUM = XOR of magic(2) + len(2) + payload(N)
#define HSPI_FRAME_MAGIC            0xAA55
#define HSPI_FRAME_HEADER_SIZE      4    // magic(2) + len(2)
#define HSPI_FRAME_CHECKSUM_SIZE    1
#define HSPI_FRAME_OVERHEAD         (HSPI_FRAME_HEADER_SIZE + HSPI_FRAME_CHECKSUM_SIZE)  // 5
#define HSPI_FRAME_MAX_PAYLOAD      (HSPI_MAX_TRANS_LEN - HSPI_FRAME_OVERHEAD)  // 1019

/**
 * @brief SPI 角色枚举
 */
typedef enum {
    HSPI_ROLE_SLAVE = 0,   // 从机模式（默认，等待外部主机时钟）
    HSPI_ROLE_MASTER       // 主机模式（主动产生时钟）
} hspi_role_t;

/**
 * @brief 初始化 HSPI 从机驱动（默认角色）
 * 
 * @return esp_err_t 
 */
esp_err_t hspi_slave_init(void);

/**
 * @brief 运行时切换 SPI 角色（主机 ↔ 从机）
 * 
 * 切换时自动释放旧角色资源、初始化新角色。
 * 若角色未变则直接返回 ESP_OK。
 * 
 * @param role 目标角色
 * @return esp_err_t 
 */
esp_err_t hspi_set_role(hspi_role_t role);

/**
 * @brief 获取当前 SPI 角色
 * @return hspi_role_t 
 */
hspi_role_t hspi_get_role(void);

/**
 * @brief 上层数据发送接口 (非阻塞)
 * 
 * @param data 待发送的数据指针
 * @param len  数据长度
 * @return esp_err_t ESP_OK 表示成功压入发送队列，ESP_ERR_TIMEOUT 表示队列已满
 */
esp_err_t hspi_slave_send(const uint8_t *data, size_t len);

/** 接收回调类型：在 SPI 任务上下文中调用，应快速返回，禁止阻塞 */
typedef void (*hspi_rx_callback_t)(const uint8_t *data, size_t len);

/**
 * @brief 注册接收回调（实时推送，在 SPI 任务上下文调用）
 * @param cb 回调函数指针，传 NULL 取消注册
 * @note  回调中禁止阻塞操作；与 hspi_slave_recv() 可并存
 */
void hspi_slave_register_rx_callback(hspi_rx_callback_t cb);

/**
 * @brief 轮询接收数据（同步方式，独立于回调）
 * @param buf        接收缓冲区
 * @param max_len    缓冲区最大长度
 * @param timeout_ms 等待超时 (ms)，0 表示立即返回
 * @return 实际接收字节数，0 表示无数据或超时
 */
size_t hspi_slave_recv(uint8_t *buf, size_t max_len, uint32_t timeout_ms);

/**
 * @brief 查询 SPI 链路是否活跃（STM32 是否在线响应）
 * @return true  链路正常，可以发送
 * @return false 链路断连，发送会直接被丢弃
 */
bool hspi_slave_is_link_active(void);

/**
 * @brief 复位 HSPI 从机状态：清空队列、重置健康计数器、拉低就绪信号
 * @note  在检测到链路异常恢复后调用，或在系统级复位时使用
 */
void hspi_slave_reset(void);

/**
 * @brief 请求恢复 HSPI 链路（外部触发）
 * @note  链路断连后，hspi_slave_task 进入静默等待状态，不再自动重试。
 *        需要外部模块（如 BLE 指令、MQTT 指令、定时器等）调用此函数
 *        来触发一次链路恢复尝试。
 */
void hspi_slave_request_recovery(void);

// ── SPI 测试开关 ──────────────────────────────────────────────
// 启用后系统启动时自动运行 SPI 数据收发测试，用于验证 HSPI 链路。
// 可在 build_flags 中通过 -DHSPI_TEST_ENABLE=1 全局开启。
#ifndef HSPI_TEST_ENABLE
#define HSPI_TEST_ENABLE 0
#endif

#if HSPI_TEST_ENABLE

void spi_test_start(void);
void spi_test_stop(void);

#endif

#ifdef __cplusplus
}
#endif

#endif // HSPI_SLAVE_H
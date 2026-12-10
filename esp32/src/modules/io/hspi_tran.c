#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/spi_slave.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_task_wdt.h"
#include "hspi.h"

// printf 在 ESP-IDF 中输出到 UART0（与 Serial 同一路），
// 此处作为 ESP_LOG 的保底，确保即使日志级别被屏蔽也能看到输出

static const char *TAG = "HSPI_SLAVE";

// ── 日志版本标识 ──────────────────────────────────────────────
// 2026-07-21: v2 - 增加详细初始化/事务/GPIO 诊断日志
#define HSPI_LOG_VERSION "v2-diagnostic-20260721"

// ── 注意：日志级别在 hspi_slave_init() 开头显式设置 ────────
// Arduino 框架下 ESP-IDF 日志级别可能默认为 NONE，
// 因此 hspi_slave_init() 开头同时使用 Serial.printf + esp_log_level_set
// 确保即使 ESP_LOG 不工作也能看到输出。

// ── 内部数据包结构 ──────────────────────────────────────────────
typedef struct {
    uint8_t *data;  // TX 数据缓冲区指针 (动态分配)
    size_t len;     // TX 数据长度
} hspi_tx_packet_t;

typedef struct {
    uint8_t *data;  // RX 数据缓冲区指针 (动态分配)
    size_t len;     // RX 有效字节数
} hspi_rx_packet_t;

// ── 队列与回调 ──────────────────────────────────────────────────
static QueueHandle_t s_hspi_tx_queue = NULL;
static QueueHandle_t s_hspi_rx_queue = NULL;
static hspi_rx_callback_t s_rx_callback = NULL;
static bool s_is_initialized = false;

// ── 保存总线配置用于驱动重建 ────────────────────────────────────
static spi_bus_config_t s_buscfg;
static spi_slave_interface_config_t s_slvcfg;

// ── 角色与主机模式 ──────────────────────────────────────────────
static hspi_role_t s_current_role = HSPI_ROLE_SLAVE;
static spi_device_handle_t s_master_handle = NULL;
static spi_device_interface_config_t s_master_devcfg;

// ── 角色切换同步 ──────────────────────────────────────────────
static volatile hspi_role_t s_requested_role = HSPI_ROLE_SLAVE;
static volatile bool s_role_switch_ack = false;
static volatile esp_err_t s_role_switch_result = ESP_OK;

// ── 连接健康跟踪 ──────────────────────────────────────────────
#define MAX_CONSECUTIVE_FAILURES   3    // 连续失败阈值
#define SPI_TRANS_TIMEOUT_MS       5000  // 单次事务超时

// spi_slave_get_trans_result() 超时后 SPI 驱动仍持有对 tx/rx 缓冲区的
// DMA 引用。ESP-IDF 无 spi_slave_queue_reset() API 可单独取消挂起事务，
// 因此任何超时都必须重建驱动（spi_slave_free + reinit）以安全清理。

// 健康跟踪仅跟踪真实硬件错误（排队失败、主机传输失败），不跟踪从机超时。
// 从机模式下，主机未发起传输导致的超时是正常行为——slave 应无限重试。
// 超过 MAX_CONSECUTIVE_FAILURES 次连续硬件错误后，链路标记为断连，
// hspi_slave_task 停止所有重试，静默等待外部调用 hspi_slave_request_recovery()。

static uint8_t  s_consecutive_failures = 0;
static bool     s_link_active = true;
static volatile bool s_recovery_requested = false;
static uint32_t s_last_success_tick = 0;

// ── 复位请求标志（由 hspi_slave_reset 设置，任务循环中安全执行）──
static volatile bool s_reset_requested = false;

// ── 诊断计数器：统计 hspi_slave_send 成功入队次数 ──
static uint32_t s_tx_enqueue_ok = 0;

// ── 最后有效 TX 数据缓存（空事务时重发，避免 STM32 读到全零）──
// RDY 引脚未连接，STM32 以固定频率轮询 SPI；无新数据时重复最后一帧。
static uint8_t s_last_tx_buf[HSPI_MAX_TRANS_LEN] = {0};

// ── 运行时数据流监控开关（默认关闭，其他组件可设为 true 以启用）──
bool spi_monitor = true;

// ── MISO 引脚电平诊断 ──────────────────────────────────────────
// 启用后每次事务完成时读取 MISO 实际 GPIO 电平，与 tx_buffer[0] 比对。
// MISO=高电平但 tx_buf=0x00 → ESP32 没有真正驱动 MISO（高阻+上拉）。
#ifndef HSPI_MISO_DIAG_ENABLE
#define HSPI_MISO_DIAG_ENABLE 1
#endif

// ── 前置声明 ────────────────────────────────────────────────────
static void hspi_flush_tx_queue(void);
static void hspi_flush_rx_queue(void);
static void hspi_rebuild_driver(void);
static void hspi_rebuild_master_bus(void);

// ── 调试辅助 ──────────────────────────────────────────────────
/**
 * @brief 转储所有 SPI 相关 GPIO 引脚电平，用于诊断物理层问题
 */
static void hspi_log_gpio_status(const char *label)
{
    int mosi = gpio_get_level(HSPI_MOSI_PIN);
    int miso = gpio_get_level(HSPI_MISO_PIN);
    int sclk = gpio_get_level(HSPI_SCLK_PIN);
    int cs   = gpio_get_level(HSPI_CS_PIN);
    int rdy  = gpio_get_level(HSPI_RDY_PIN);
    ESP_LOGI(TAG, "[GPIO %s] MOSI(%d)=%d MISO(%d)=%d SCLK(%d)=%d CS(%d)=%d RDY(%d)=%d",
             label,
             HSPI_MOSI_PIN, mosi,
             HSPI_MISO_PIN, miso,
             HSPI_SCLK_PIN, sclk,
             HSPI_CS_PIN,   cs,
             HSPI_RDY_PIN,  rdy);
}

#if HSPI_DATA_MONITOR_ENABLE
/**
 * @brief 打印一行 HEX 数据（纯 printf，不受 ESP_LOG 级别影响）
 */
static void hspi_print_hex_line(const char *label, const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0) return;
    size_t show = (len > 32) ? 32 : len;
    printf("%s len=%u data=", label, (unsigned)len);
    for (size_t i = 0; i < show; i++) {
        printf("%02X ", data[i]);
    }
    if (len > 32) printf("...");
    printf("\r\n");
}

/**
 * @brief 打印 MOSI / MISO 数据流内容（HEX），用于协议调试
 * 
 * @param role_label "SLAVE" 或 "MASTER"，标识当前角色
 * @param mosi_data MOSI 线数据指针 (Master Out)
 * @param mosi_len  MOSI 数据长度
 * @param miso_data MISO 线数据指针 (Slave Out)
 * @param miso_len  MISO 数据长度
 */
static void hspi_log_data_stream(const char *role_label,
                                  const uint8_t *mosi_data, size_t mosi_len,
                                  const uint8_t *miso_data, size_t miso_len)
{
    // 运行时开关：默认关闭，其他组件设 spi_monitor = true 后开始输出
    if (!spi_monitor) return;

    static TickType_t s_last_log = 0;
    TickType_t now = xTaskGetTickCount();
    if ((now - s_last_log) < pdMS_TO_TICKS(1000)) return;
    s_last_log = now;

    hspi_print_hex_line("MOSI", mosi_data, mosi_len);
    hspi_print_hex_line("MISO", miso_data, miso_len);
}
#endif // HSPI_DATA_MONITOR_ENABLE

/**
 * @brief 清空发送队列
 */
static void hspi_flush_tx_queue(void)
{
    if (s_hspi_tx_queue == NULL) return;

    hspi_tx_packet_t flush_pkt;
    UBaseType_t flushed = 0;
    while (xQueueReceive(s_hspi_tx_queue, &flush_pkt, 0) == pdTRUE) {
        if (flush_pkt.data != NULL) {
            free(flush_pkt.data);
            flush_pkt.data = NULL;
        }
        flushed++;
    }
    if (flushed > 0) {
        ESP_LOGW(TAG, "Flushed %u pending TX packet(s).", (unsigned)flushed);
    }
    gpio_set_level(HSPI_RDY_PIN, 0);
}

/**
 * @brief 清空接收队列
 */
static void hspi_flush_rx_queue(void)
{
    if (s_hspi_rx_queue == NULL) return;

    hspi_rx_packet_t flush_pkt;
    UBaseType_t flushed = 0;
    while (xQueueReceive(s_hspi_rx_queue, &flush_pkt, 0) == pdTRUE) {
        if (flush_pkt.data != NULL) {
            free(flush_pkt.data);
            flush_pkt.data = NULL;
        }
        flushed++;
    }
    if (flushed > 0) {
        ESP_LOGW(TAG, "Flushed %u pending RX packet(s).", (unsigned)flushed);
    }
}

#if HSPI_FRAME_CHECK_ENABLE
/**
 * @brief 验证 HSPI 帧完整性
 * @return true  帧有效，payload 可安全使用
 * @return false 帧损坏（magic 不匹配或 checksum 错误）
 */
static bool hspi_verify_frame(const uint8_t *data, size_t len)
{
    // 最小长度：magic(2) + len(2) + checksum(1)
    if (len < HSPI_FRAME_OVERHEAD) return false;

    uint16_t magic = (uint16_t)data[0] << 8 | data[1];
    if (magic != HSPI_FRAME_MAGIC) return false;

    uint16_t payload_len = (uint16_t)data[2] << 8 | data[3];
    if (payload_len + HSPI_FRAME_OVERHEAD > len) return false;
    // 双重防御：防止恶意帧或电磁干扰构造超长 payload_len
    if (payload_len > HSPI_FRAME_MAX_PAYLOAD) return false;

    // XOR 校验：magic + len + payload
    uint8_t checksum = 0;
    for (size_t i = 0; i < payload_len + HSPI_FRAME_HEADER_SIZE; i++) {
        checksum ^= data[i];
    }
    return (checksum == data[payload_len + HSPI_FRAME_HEADER_SIZE]);
}

/**
 * @brief 封装 HSPI 帧（magic + len + payload + checksum）
 * @param data    原始 payload 数据
 * @param len     payload 长度
 * @param out_len 输出：完整帧长度
 * @return 动态分配的帧缓冲区（调用者负责释放），失败返回 NULL
 */
static uint8_t *hspi_wrap_frame(const uint8_t *data, size_t len, size_t *out_len)
{
    if (data == NULL || len == 0 || len > HSPI_FRAME_MAX_PAYLOAD) {
        return NULL;
    }
    *out_len = len + HSPI_FRAME_OVERHEAD;
    uint8_t *frame = calloc(1, *out_len);
    if (frame == NULL) return NULL;

    frame[0] = (HSPI_FRAME_MAGIC >> 8) & 0xFF;
    frame[1] = HSPI_FRAME_MAGIC & 0xFF;
    frame[2] = (len >> 8) & 0xFF;
    frame[3] = len & 0xFF;
    memcpy(frame + HSPI_FRAME_HEADER_SIZE, data, len);

    uint8_t checksum = 0;
    for (size_t i = 0; i < len + HSPI_FRAME_HEADER_SIZE; i++) {
        checksum ^= frame[i];
    }
    frame[len + HSPI_FRAME_HEADER_SIZE] = checksum;
    return frame;
}
#endif

/**
 * @brief 分发接收数据：回调 + 入队
 */
static void hspi_dispatch_rx_data(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0) return;

#if HSPI_FRAME_CHECK_ENABLE
    // 帧校验：只分发有效帧的 payload，无效帧静默丢弃
    if (!hspi_verify_frame(data, len)) {
        ESP_LOGW(TAG, "RX frame check failed (%u bytes), dropped.", (unsigned)len);
        return;
    }
    uint16_t payload_len = (uint16_t)data[2] << 8 | data[3];
    data += HSPI_FRAME_OVERHEAD;
    len = payload_len;
    if (len == 0) return;
#endif

    // 1. 回调通知 (在 SPI 任务上下文，需快速返回)
    if (s_rx_callback != NULL) {
        s_rx_callback(data, len);
    }

    // 2. 入队供轮询者消费
    if (s_hspi_rx_queue != NULL) {
        uint8_t *rx_copy = malloc(len);
        if (rx_copy != NULL) {
            memcpy(rx_copy, data, len);
            hspi_rx_packet_t rx_pkt = { .data = rx_copy, .len = len };
            if (xQueueSend(s_hspi_rx_queue, &rx_pkt, 0) != pdPASS) {
                // 队列满：丢弃最旧数据后重试一次
                hspi_rx_packet_t old_pkt;
                if (xQueueReceive(s_hspi_rx_queue, &old_pkt, 0) == pdTRUE) {
                    free(old_pkt.data);
                }
                if (xQueueSend(s_hspi_rx_queue, &rx_pkt, 0) != pdPASS) {
                    free(rx_copy);
                }
            }
        }
    }
}

/**
 * @brief 重建 SPI 驱动（超时后清理僵尸事务的唯一手段）
 * @note  ESP-IDF 从机驱动无 spi_slave_queue_reset() API，
 *        只能通过 spi_slave_free + spi_slave_initialize 重建
 * 
 * 安全保护：
 *   STM32 若在传输中挂死且 CS 保持低电平，ESP32 硬件事务无法完成，
 *   导致 spi_slave_free() 内部 spi_slave_disable() 无限等待。
 *   本函数在调用 free 前检测 CS 引脚，若被拉低则临时接管 GPIO
 *   强制拉高（模拟 CS 释放），释放硬件后再安全销毁驱动。
 */
static void hspi_rebuild_driver(void)
{
    ESP_LOGW(TAG, "=== Rebuilding SPI driver (clear stale transactions) ===");

    // ── 记录重建前状态 ──
    ESP_LOGI(TAG, "  state: link_active=%d consecutive_failures=%u recovery_requested=%d",
             s_link_active, (unsigned)s_consecutive_failures, s_recovery_requested);
    hspi_log_gpio_status("PRE_REBUILD");

    // ── 检查 CS 引脚是否被 STM32 拉低（可能导致 free 卡死） ──
    int cs_level = gpio_get_level(HSPI_CS_PIN);
    ESP_LOGI(TAG, "  CS(GPIO%d) level=%d before spi_slave_free", HSPI_CS_PIN, cs_level);
    if (cs_level == 0) {
        ESP_LOGW(TAG, "  CS is LOW! STM32 may still be holding CS active. "
                 "spi_slave_free could block. Consider HW issue.");
    }

    // ── 安全销毁驱动 ──
    // 注意：不操作 CS 引脚！从机模式下 CS 完全由 STM32 主机控制。
    // 强制切换 CS 为 GPIO 输出会与 STM32 的 NSS HARD_OUTPUT 冲突，
    // 导致 STM32 SPI 外设 Mode Fault，后续所有 DMA 传输永久失败。
    ESP_LOGI(TAG, "  Calling spi_slave_free(HOST=%d)...", VSPI_HOST);
    esp_err_t free_ret = spi_slave_free(VSPI_HOST);
    ESP_LOGI(TAG, "  spi_slave_free returned: %s", esp_err_to_name(free_ret));
    vTaskDelay(pdMS_TO_TICKS(10));

    // ── 重建后 GPIO 状态 ──
    hspi_log_gpio_status("POST_FREE");

    // ── 重建驱动（重新配置 CS 引脚为 SPI 功能） ──
    ESP_LOGI(TAG, "  Calling spi_slave_initialize(HOST=%d, DMA=SPI_DMA_CH_AUTO)...", VSPI_HOST);
    ESP_LOGI(TAG, "    Bus: MOSI=%d MISO=%d SCLK=%d max_sz=%d",
             s_buscfg.mosi_io_num, s_buscfg.miso_io_num,
             s_buscfg.sclk_io_num, s_buscfg.max_transfer_sz);
    ESP_LOGI(TAG, "    Slave: mode=%d CS=%d queue_size=%d",
             s_slvcfg.mode, s_slvcfg.spics_io_num, s_slvcfg.queue_size);
    esp_err_t ret = spi_slave_initialize(VSPI_HOST, &s_buscfg, &s_slvcfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "  spi_slave_initialize FAILED: %s (0x%x)", esp_err_to_name(ret), ret);
        s_link_active = false;
        hspi_log_gpio_status("REBUILD_FAIL");
        return;
    }

    ESP_LOGI(TAG, "  spi_slave_initialize OK");
    hspi_log_gpio_status("POST_REBUILD");
    ESP_LOGI(TAG, "=== SPI driver rebuild complete ===");
}

/**
 * @brief 重建主机 SPI 总线（超时/故障后恢复）
 * @note  先 remove device → free bus → reinit bus → re-add device
 */
static void hspi_rebuild_master_bus(void)
{
    ESP_LOGW(TAG, "=== Rebuilding master SPI bus ===");
    ESP_LOGI(TAG, "  state: link_active=%d consecutive_failures=%u",
             s_link_active, (unsigned)s_consecutive_failures);
    hspi_log_gpio_status("PRE_MASTER_REBUILD");

    if (s_master_handle != NULL) {
        ESP_LOGI(TAG, "  Removing master device...");
        esp_err_t rm_ret = spi_bus_remove_device(s_master_handle);
        ESP_LOGI(TAG, "  spi_bus_remove_device returned: %s", esp_err_to_name(rm_ret));
        s_master_handle = NULL;
    }

    ESP_LOGI(TAG, "  Freeing SPI bus (HOST=%d)...", VSPI_HOST);
    esp_err_t free_ret = spi_bus_free(VSPI_HOST);
    ESP_LOGI(TAG, "  spi_bus_free returned: %s", esp_err_to_name(free_ret));
    vTaskDelay(pdMS_TO_TICKS(10));
    hspi_log_gpio_status("POST_BUS_FREE");

    ESP_LOGI(TAG, "  Reinitializing SPI bus (HOST=%d, DMA=SPI_DMA_CH_AUTO)...", VSPI_HOST);
    ESP_LOGI(TAG, "    Bus: MOSI=%d MISO=%d SCLK=%d max_sz=%d",
             s_buscfg.mosi_io_num, s_buscfg.miso_io_num,
             s_buscfg.sclk_io_num, s_buscfg.max_transfer_sz);
    esp_err_t ret = spi_bus_initialize(VSPI_HOST, &s_buscfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "  spi_bus_initialize FAILED: %s (0x%x)", esp_err_to_name(ret), ret);
        s_link_active = false;
        hspi_log_gpio_status("MASTER_BUS_INIT_FAIL");
        return;
    }
    ESP_LOGI(TAG, "  spi_bus_initialize OK");

    ESP_LOGI(TAG, "  Adding master device (mode=%d, clock=%dHz, CS=%d)...",
             s_master_devcfg.mode, s_master_devcfg.clock_speed_hz, s_master_devcfg.spics_io_num);
    ret = spi_bus_add_device(VSPI_HOST, &s_master_devcfg, &s_master_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "  spi_bus_add_device FAILED: %s (0x%x)", esp_err_to_name(ret), ret);
        spi_bus_free(VSPI_HOST);
        s_link_active = false;
        hspi_log_gpio_status("MASTER_DEV_ADD_FAIL");
        return;
    }

    ESP_LOGI(TAG, "  spi_bus_add_device OK");
    hspi_log_gpio_status("POST_MASTER_REBUILD");
    ESP_LOGI(TAG, "=== Master SPI bus rebuild complete ===");
}

/**
 * @brief 更新连接健康状态
 */
static void hspi_update_link_health(bool success)
{
    if (success) {
        uint8_t prev_failures = s_consecutive_failures;
        s_consecutive_failures = 0;
        if (!s_link_active) {
            s_link_active = true;
            ESP_LOGI(TAG, "SPI link RESTORED (had %u prior failures).", (unsigned)prev_failures);
            hspi_log_gpio_status("LINK_RESTORED");
        }
        s_last_success_tick = (uint32_t)(esp_timer_get_time() / 1000ULL);
    } else {
        s_consecutive_failures++;
        ESP_LOGW(TAG, "SPI transaction FAILURE #%u/%u (link_active=%d)",
                 (unsigned)s_consecutive_failures, MAX_CONSECUTIVE_FAILURES, s_link_active);

        if (s_consecutive_failures >= MAX_CONSECUTIVE_FAILURES && s_link_active) {
            s_link_active = false;
            uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
            uint32_t since_last_ok = (s_last_success_tick > 0) ? (now_ms - s_last_success_tick) : 0;
            ESP_LOGE(TAG, "=== SPI LINK DOWN ===");
            ESP_LOGE(TAG, "  consecutive_failures=%u threshold=%u", 
                     (unsigned)s_consecutive_failures, MAX_CONSECUTIVE_FAILURES);
            ESP_LOGE(TAG, "  last_success_was=%ums ago", (unsigned)since_last_ok);
            hspi_log_gpio_status("LINK_DOWN");
            ESP_LOGE(TAG, "  Flushing TX/RX queues and entering recovery-wait mode.");
            hspi_flush_tx_queue();
            hspi_flush_rx_queue();
        }
    }
}

/**
 * @brief 尝试恢复 SPI 链路（由外部请求触发）
 * @return true  恢复成功，链路可用
 * @return false 无恢复请求，链路仍断连
 */
static bool hspi_try_recover_link(void)
{
    if (!s_recovery_requested) {
        return false;
    }
    s_recovery_requested = false;

    ESP_LOGI(TAG, "Recovery triggered externally, resetting HSPI link...");
    s_consecutive_failures = 0;
    s_link_active = true;
    hspi_flush_tx_queue();
    hspi_flush_rx_queue();

    ESP_LOGI(TAG, "Recovery proceeding: rebuilding driver for %s...",
             s_current_role == HSPI_ROLE_SLAVE ? "SLAVE" : "MASTER");
    hspi_log_gpio_status("PRE_RECOVERY");

    if (s_current_role == HSPI_ROLE_SLAVE) {
        hspi_rebuild_driver();
    } else {
        hspi_rebuild_master_bus();
    }

    if (s_link_active) {
        ESP_LOGI(TAG, "Recovery SUCCESS, link is active again.");
    } else {
        ESP_LOGE(TAG, "Recovery FAILED, link still down.");
    }
    return s_link_active;
}

// ══════════════════════════════════════════════════════════════
// SPI 传输任务 (核心) — 同时支持从机与主机模式
// ══════════════════════════════════════════════════════════════
// 从机模式：始终预排一个事务，确保外部主机随时可发起 SPI 传输。
//           前一个事务完成后立即排队下一个，无间隙等待。
// 主机模式：阻塞等待 TX 队列，有数据时主动发起传输，生成时钟。
// ══════════════════════════════════════════════════════════════

/**
 * @brief 从机模式单次传输（预排事务 + 等待主机时钟）
 */
static void hspi_slave_loop_iteration(void)
{
    hspi_tx_packet_t tx_packet;
    spi_slave_transaction_t trans;
    memset(&trans, 0, sizeof(trans));

    static uint32_t s_iter_count = 0;
    s_iter_count++;

    // ── 断连态：静默等待外部恢复触发 ──
    if (!s_link_active) {
        if (!hspi_try_recover_link()) {
            gpio_set_level(HSPI_RDY_PIN, 0);
            if (s_iter_count % 20 == 0) {  // 每 10s 打印一次（500ms×20）
                ESP_LOGW(TAG, "Link DOWN, waiting for recovery (iter=%u, failures=%u)...",
                         (unsigned)s_iter_count, (unsigned)s_consecutive_failures);
                hspi_log_gpio_status("LINK_DOWN_WAIT");
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            return;
        }
    }

    // ── 非阻塞取 TX 数据 ──
    bool has_tx = (xQueueReceive(s_hspi_tx_queue, &tx_packet, 0) == pdTRUE);

    // ── 无 TX 数据：排队空事务保持链路活跃 + 接收下行数据 ──
    // ponytail: 空事务 MISO 不填零，改发最后有效数据包，
    // 避免 STM32 固定轮询时读到全零（RDY 引脚未连接）。
    if (!has_tx) {
        gpio_set_level(HSPI_RDY_PIN, 0);

        static uint32_t s_rx_idle = 0;
        s_rx_idle++;

        // 每 ~5s 打印一次空闲状态，确认从机在监听
        if (s_rx_idle % 50 == 0) {
            printf("[HSPI_SLAVE] Waiting for STM32 SPI transfer... (idle_count=%u)\r\n",
                   (unsigned)s_rx_idle);
            hspi_log_gpio_status("RX_IDLE");
        }

        uint8_t *rx_only = malloc(HSPI_MAX_TRANS_LEN);
        if (rx_only == NULL) {
            vTaskDelay(pdMS_TO_TICKS(10));
            return;
        }
        memset(rx_only, 0x00, HSPI_MAX_TRANS_LEN);

        // ── 用最后有效数据填充 MISO，避免全零 ──
        spi_slave_transaction_t empty_trans;
        memset(&empty_trans, 0, sizeof(empty_trans));
        empty_trans.length    = HSPI_MAX_TRANS_LEN * 8;
        empty_trans.tx_buffer = s_last_tx_buf;  // 最新有效数据（静态，免分配）
        empty_trans.rx_buffer = rx_only;

        esp_err_t eq_ret = spi_slave_queue_trans(VSPI_HOST, &empty_trans, 0);
        if (eq_ret != ESP_OK) {
            free(rx_only);
            hspi_rebuild_driver();
            vTaskDelay(pdMS_TO_TICKS(10));
            return;
        }

        spi_slave_transaction_t *got;
        eq_ret = spi_slave_get_trans_result(VSPI_HOST, &got, pdMS_TO_TICKS(100));

        if (eq_ret == ESP_OK) {
            s_rx_idle = 0;
            size_t rx_len = (got->trans_len > 0) ? got->trans_len / 8 : 0;
            if (rx_len > 0) {
                hspi_dispatch_rx_data(rx_only, rx_len);
            }
            hspi_update_link_health(true);
        } else {
            hspi_rebuild_driver();
        }

        free(rx_only);
        return;
    }

    // 诊断：打印前 8 字节确认数据内容
    #if HSPI_DATA_MONITOR_ENABLE
    printf("[DBG_SLV] iter=%u TX len=%u data[0..7]=",
           (unsigned)s_iter_count, (unsigned)tx_packet.len);
    for (int _i = 0; _i < 8 && _i < (int)tx_packet.len; _i++)
        printf("%02X ", tx_packet.data[_i]);
    printf("\n");

    ESP_LOGI(TAG, "[iter=%u] TX data available: len=%u",
             (unsigned)s_iter_count, (unsigned)tx_packet.len);
    #endif

    // ── 采样事务前 GPIO 状态 ──
    int cs_before = gpio_get_level(HSPI_CS_PIN);
    int sclk_before = gpio_get_level(HSPI_SCLK_PIN);
    int mosi_before = gpio_get_level(HSPI_MOSI_PIN);
    #if HSPI_DATA_MONITOR_ENABLE
    printf("[DBG_SLV] iter=%u GPIO before: CS=%d SCLK=%d MOSI=%d\n",
           (unsigned)s_iter_count, cs_before, sclk_before, mosi_before);
    #endif

    // ── 分配 DMA 缓冲区 ──
    uint8_t *tx_buf = calloc(1, HSPI_MAX_TRANS_LEN);
    uint8_t *rx_buf = calloc(1, HSPI_MAX_TRANS_LEN);
    if (tx_buf == NULL || rx_buf == NULL) {
        ESP_LOGE(TAG, "[iter=%u] DMA buffer calloc failed (tx=%p rx=%p)",
                 (unsigned)s_iter_count, (void*)tx_buf, (void*)rx_buf);
        free(tx_buf);
        free(rx_buf);
        free(tx_packet.data);
        gpio_set_level(HSPI_RDY_PIN, 0);
        hspi_update_link_health(false);
        return;
    }

    size_t copy_len = (tx_packet.len < HSPI_MAX_TRANS_LEN)
                      ? tx_packet.len : HSPI_MAX_TRANS_LEN;
    memcpy(tx_buf, tx_packet.data, copy_len);
    ESP_LOGI(TAG, "[iter=%u] Copied TX data: req=%u copied=%u",
             (unsigned)s_iter_count, (unsigned)tx_packet.len, (unsigned)copy_len);
    free(tx_packet.data);

    // ── 缓存最后有效数据，供空事务重发（避免 STM32 轮询读到全零）──
    if (copy_len > 0) {
        memcpy(s_last_tx_buf, tx_buf, HSPI_MAX_TRANS_LEN);
    }

    // ── 排队 SPI 事务（先 queue，再拉高 RDY，避免竞态） ──
    trans.length    = HSPI_MAX_TRANS_LEN * 8;
    trans.tx_buffer = tx_buf;
    trans.rx_buffer = rx_buf;

    ESP_LOGI(TAG, "[iter=%u] Pre-transaction GPIO: CS=%d SCLK=%d MOSI=%d",
             (unsigned)s_iter_count, cs_before, sclk_before, mosi_before);

    TickType_t queue_start = xTaskGetTickCount();
    esp_err_t ret = spi_slave_queue_trans(VSPI_HOST, &trans, 0);
    TickType_t queue_end = xTaskGetTickCount();
    
    if (ret != ESP_OK) {
        #if HSPI_DATA_MONITOR_ENABLE
        printf("[DBG_SLV] iter=%u QUEUE_TRANS_FAIL: %s (0x%x)\n",
               (unsigned)s_iter_count, esp_err_to_name(ret), ret);
        ESP_LOGE(TAG, "[iter=%u] spi_slave_queue_trans FAILED: %s (0x%x) elapsed=%ums",
                 (unsigned)s_iter_count, esp_err_to_name(ret), ret,
                 (unsigned)((queue_end - queue_start) * portTICK_PERIOD_MS));
        hspi_log_gpio_status("QUEUE_FAIL");
        #endif
        free(tx_buf);
        free(rx_buf);
        hspi_update_link_health(false);
        return;
    }

    // ── 事务已安全排队，通过 RDY↑ 通知 STM32 可以发起 SPI 传输 ──
    gpio_set_level(HSPI_RDY_PIN, 0);
    gpio_set_level(HSPI_RDY_PIN, 1);

    // ── 等待外部主机完成传输 ──
    spi_slave_transaction_t *ret_trans;
    TickType_t wait_start = xTaskGetTickCount();
    ret = spi_slave_get_trans_result(VSPI_HOST, &ret_trans,
                                     pdMS_TO_TICKS(SPI_TRANS_TIMEOUT_MS));
    TickType_t wait_end = xTaskGetTickCount();
    uint32_t wait_ms = (uint32_t)((wait_end - wait_start) * portTICK_PERIOD_MS);

    if (ret == ESP_OK) {
        size_t rx_len = (ret_trans->trans_len > 0) ? ret_trans->trans_len / 8 : 0;
        size_t tx_len = (ret_trans->length > 0) ? ret_trans->length / 8 : 0;

        // 诊断：打印事务结果与 MISO 前 8 字节
        #if HSPI_DATA_MONITOR_ENABLE
        printf("[DBG_SLV] iter=%u TRANS_OK wait=%ums tx_len=%u rx_len=%u "
               "tx[0..7]=",
               (unsigned)s_iter_count, (unsigned)wait_ms,
               (unsigned)tx_len, (unsigned)rx_len);
        for (int _i = 0; _i < 8 && _i < (int)tx_len; _i++)
            printf("%02X ", tx_buf[_i]);
        printf("rx[0..7]=");
        for (int _i = 0; _i < 8 && _i < (int)rx_len; _i++)
            printf("%02X ", rx_buf[_i]);
        printf("\n");
        #endif

        // ── 采样事务后 GPIO ──
        int cs_after  = gpio_get_level(HSPI_CS_PIN);
        int sclk_after = gpio_get_level(HSPI_SCLK_PIN);

        ESP_LOGI(TAG, "[iter=%u] Transaction SUCCESS | wait=%ums | tx_len=%u rx_len=%u | "
                 "CS=%d→%d SCLK=%d→%d",
                 (unsigned)s_iter_count, (unsigned)wait_ms,
                 (unsigned)tx_len, (unsigned)rx_len,
                 cs_before, cs_after, sclk_before, sclk_after);

        if (rx_len > 0 && rx_len <= HSPI_MAX_TRANS_LEN) {
            ESP_LOGI(TAG, "[iter=%u] RX data received: %u bytes", (unsigned)s_iter_count, (unsigned)rx_len);
            ESP_LOG_BUFFER_HEX_LEVEL(TAG, rx_buf, (rx_len > 32) ? 32 : rx_len, ESP_LOG_DEBUG);
            hspi_dispatch_rx_data(rx_buf, rx_len);
        } else if (rx_len == 0) {
            ESP_LOGW(TAG, "[iter=%u] RX length is 0 (STM32 sent no data)? trans_len=%llu",
                     (unsigned)s_iter_count, (unsigned long long)ret_trans->trans_len);
        }

        hspi_update_link_health(true);

#if HSPI_DATA_MONITOR_ENABLE
        // 从机视角：MOSI = 主机发来的数据 (rx_buf)，MISO = 从机发出的数据 (tx_buf)
        hspi_log_data_stream("SLAVE", rx_buf, rx_len, tx_buf, tx_len);
#endif

        free(tx_buf);
        free(rx_buf);
    } else if (ret == ESP_ERR_TIMEOUT) {
        printf("[DBG_SLV] iter=%u TRANS_TIMEOUT wait=%ums (SPI_TRANS_TIMEOUT_MS=%d)\n",
               (unsigned)s_iter_count, (unsigned)wait_ms, SPI_TRANS_TIMEOUT_MS);
        ESP_LOGW(TAG, "[iter=%u] Transaction TIMEOUT after %ums (SPI_TRANS_TIMEOUT_MS=%d). "
                 "Host (STM32) did not initiate transfer within window.",
                 (unsigned)s_iter_count, (unsigned)wait_ms, SPI_TRANS_TIMEOUT_MS);
        ESP_LOGI(TAG, "[iter=%u] Post-timeout GPIO: CS=%d SCLK=%d MOSI=%d",
                 (unsigned)s_iter_count,
                 gpio_get_level(HSPI_CS_PIN), gpio_get_level(HSPI_SCLK_PIN),
                 gpio_get_level(HSPI_MOSI_PIN));
        free(tx_buf);
        free(rx_buf);
        hspi_log_gpio_status("TIMEOUT");
        hspi_rebuild_driver();
    } else {
        ESP_LOGE(TAG, "[iter=%u] Transaction ERROR: %s (0x%x) wait=%ums",
                 (unsigned)s_iter_count, esp_err_to_name(ret), ret, (unsigned)wait_ms);
        ESP_LOGI(TAG, "[iter=%u] Post-error GPIO: CS=%d SCLK=%d MOSI=%d",
                 (unsigned)s_iter_count,
                 gpio_get_level(HSPI_CS_PIN), gpio_get_level(HSPI_SCLK_PIN),
                 gpio_get_level(HSPI_MOSI_PIN));
        free(tx_buf);
        free(rx_buf);
        hspi_update_link_health(false);
        hspi_log_gpio_status("TRANS_ERR");
        hspi_rebuild_driver();
    }
}

/**
 * @brief 主机模式单次传输（等待 TX 数据 → 主动发起传输）
 */
static void hspi_master_loop_iteration(void)
{
    hspi_tx_packet_t tx_packet;
    static uint32_t s_miter = 0;
    s_miter++;

    // ── 阻塞等待 TX 数据（最大 100ms 超时，用于检查断连） ──
    bool has_tx = (xQueueReceive(s_hspi_tx_queue, &tx_packet, pdMS_TO_TICKS(100)) == pdTRUE);

    // ── 断连态：静默等待外部恢复触发 ──
    if (!s_link_active) {
        if (!hspi_try_recover_link()) {
            if (s_miter % 20 == 0) {
                ESP_LOGW(TAG, "[M iter=%u] Link DOWN, waiting for recovery...", (unsigned)s_miter);
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            return;
        }
    }

    if (has_tx) {
        ESP_LOGI(TAG, "[M iter=%u] TX data available: len=%u",
                 (unsigned)s_miter, (unsigned)tx_packet.len);
    }

    // ── 采样事务前 GPIO ──
    int cs_before = gpio_get_level(HSPI_CS_PIN);
    int sclk_before = gpio_get_level(HSPI_SCLK_PIN);

    // ── 分配 DMA 缓冲区 ──
    uint8_t *tx_buf = calloc(1, HSPI_MAX_TRANS_LEN);
    uint8_t *rx_buf = calloc(1, HSPI_MAX_TRANS_LEN);
    if (tx_buf == NULL || rx_buf == NULL) {
        ESP_LOGE(TAG, "[M iter=%u] DMA buffer calloc failed", (unsigned)s_miter);
        free(tx_buf);
        free(rx_buf);
        if (has_tx) free(tx_packet.data);
        hspi_update_link_health(false);
        return;
    }

    if (has_tx) {
        size_t copy_len = (tx_packet.len < HSPI_MAX_TRANS_LEN)
                          ? tx_packet.len : HSPI_MAX_TRANS_LEN;
        memcpy(tx_buf, tx_packet.data, copy_len);
        free(tx_packet.data);
    }
    // 无 TX 数据: 仍发起空事务（可轮询接收从机数据）

    // ── 主机发起 SPI 传输（主动产生时钟） ──
    spi_transaction_t trans = {
        .length    = HSPI_MAX_TRANS_LEN * 8,
        .tx_buffer = tx_buf,
        .rx_buffer = rx_buf,
    };

    ESP_LOGI(TAG, "[M iter=%u] Pre-transmit GPIO: CS=%d SCLK=%d",
             (unsigned)s_miter, cs_before, sclk_before);

    TickType_t tx_start = xTaskGetTickCount();
    esp_err_t ret = spi_device_transmit(s_master_handle, &trans);
    TickType_t tx_end = xTaskGetTickCount();
    uint32_t tx_ms = (uint32_t)((tx_end - tx_start) * portTICK_PERIOD_MS);

    if (ret == ESP_OK) {
        size_t rx_len = (trans.rxlength > 0) ? trans.rxlength / 8 : HSPI_MAX_TRANS_LEN;
        ESP_LOGI(TAG, "[M iter=%u] Transmit SUCCESS | took=%ums | rx_len=%u",
                 (unsigned)s_miter, (unsigned)tx_ms, (unsigned)rx_len);
        hspi_dispatch_rx_data(rx_buf, rx_len);
        hspi_update_link_health(true);

#if HSPI_DATA_MONITOR_ENABLE
        // 主机视角：MOSI = 主机发出的数据 (tx_buf)，MISO = 从机返回的数据 (rx_buf)
        hspi_log_data_stream("MASTER", tx_buf, HSPI_MAX_TRANS_LEN, rx_buf, rx_len);
#endif

        free(tx_buf);
        free(rx_buf);
    } else {
        ESP_LOGE(TAG, "[M iter=%u] spi_device_transmit FAILED: %s (0x%x) took=%ums",
                 (unsigned)s_miter, esp_err_to_name(ret), ret, (unsigned)tx_ms);
        ESP_LOGI(TAG, "[M iter=%u] Post-error GPIO: CS=%d SCLK=%d",
                 (unsigned)s_miter,
                 gpio_get_level(HSPI_CS_PIN), gpio_get_level(HSPI_SCLK_PIN));
        hspi_update_link_health(false);
        free(tx_buf);
        free(rx_buf);
        if (!s_link_active) {
            hspi_rebuild_master_bus();
        }
    }
}

/**
 * @brief 在任务上下文中执行角色切换（安全：无并发事务）
 */
static esp_err_t hspi_switch_role_in_task(hspi_role_t new_role)
{
    ESP_LOGI(TAG, "Switching role: %s -> %s",
             s_current_role == HSPI_ROLE_SLAVE ? "SLAVE" : "MASTER",
             new_role == HSPI_ROLE_SLAVE ? "SLAVE" : "MASTER");

    // ── 释放旧角色资源 ──
    if (s_current_role == HSPI_ROLE_SLAVE) {
        gpio_set_level(HSPI_RDY_PIN, 0);
        spi_slave_free(VSPI_HOST);
    } else {
        if (s_master_handle != NULL) {
            spi_bus_remove_device(s_master_handle);
            s_master_handle = NULL;
        }
        spi_bus_free(VSPI_HOST);
    }

    // ── 初始化新角色 ──
    esp_err_t ret;
    if (new_role == HSPI_ROLE_MASTER) {
        ret = spi_bus_initialize(VSPI_HOST, &s_buscfg, SPI_DMA_CH_AUTO);
        if (ret == ESP_OK) {
            ret = spi_bus_add_device(VSPI_HOST, &s_master_devcfg, &s_master_handle);
            if (ret != ESP_OK) {
                spi_bus_free(VSPI_HOST);
            }
        }
    } else {
        ret = spi_slave_initialize(VSPI_HOST, &s_buscfg, &s_slvcfg, SPI_DMA_CH_AUTO);
        if (ret == ESP_OK) {
            gpio_set_level(HSPI_RDY_PIN, 0);
        }
    }

    if (ret == ESP_OK) {
        s_current_role = new_role;
        s_link_active = true;
        s_consecutive_failures = 0;
        ESP_LOGI(TAG, "Role switch complete, now %s.",
                 new_role == HSPI_ROLE_SLAVE ? "SLAVE" : "MASTER");
    } else {
        ESP_LOGE(TAG, "Role switch failed: %s", esp_err_to_name(ret));
    }
    return ret;
}

static void hspi_slave_task(void *arg)
{
    // ── 保底：确认任务已启动 ──
    printf("[%s] === HSPI task started === (log_version=%s)\r\n", TAG, HSPI_LOG_VERSION);
    printf("[%s] Role=%s MaxTrans=%d Timeout=%dms MaxFail=%d\r\n",
           TAG,
           s_current_role == HSPI_ROLE_SLAVE ? "SLAVE" : "MASTER",
           HSPI_MAX_TRANS_LEN, SPI_TRANS_TIMEOUT_MS, MAX_CONSECUTIVE_FAILURES);

    ESP_LOGI(TAG, "=== HSPI task started ===");
    ESP_LOGI(TAG, "  Role: %s", s_current_role == HSPI_ROLE_SLAVE ? "SLAVE" : "MASTER");
    ESP_LOGI(TAG, "  Max trans len: %d", HSPI_MAX_TRANS_LEN);
    ESP_LOGI(TAG, "  Timeout: %dms", SPI_TRANS_TIMEOUT_MS);
    ESP_LOGI(TAG, "  Max consecutive failures: %d", MAX_CONSECUTIVE_FAILURES);
    hspi_log_gpio_status("TASK_START");

    // ── 注册到 Task WDT，防止传感器洪流下饿死 IDLE 触发复位 ──
    esp_task_wdt_add(NULL);
    ESP_LOGI(TAG, "  Registered with Task WDT");

    uint32_t loop_count = 0;
    while (1) {
        loop_count++;

        // ── 喂狗：每轮迭代重置 WDT，确保即使被传感器数据淹没也不触发 ──
        esp_task_wdt_reset();
        #if HSPI_DATA_MONITOR_ENABLE
        // ── 前 10 次迭代打印队列状态，诊断 TX 队列为何提前满了 ──
        if (loop_count <= 10) {
            printf("[DBG_TSK] iter=%u tx_queue=%p tx_free=%d rx_queue=%p link=%d enq_ok=%lu\n",
                   (unsigned)loop_count,
                   (void*)s_hspi_tx_queue,
                   s_hspi_tx_queue ? (int)uxQueueSpacesAvailable(s_hspi_tx_queue) : -1,
                   (void*)s_hspi_rx_queue,
                   s_link_active,
                   (unsigned long)s_tx_enqueue_ok);
        }
        #endif

        // ── 处理复位请求（在任务上下文中安全操作队列） ──
        if (s_reset_requested) {
            s_reset_requested = false;
            ESP_LOGW(TAG, "Task executing deferred reset...");
            hspi_flush_tx_queue();
            hspi_flush_rx_queue();
            gpio_set_level(HSPI_RDY_PIN, 0);
            ESP_LOGI(TAG, "Deferred reset done.");
            hspi_log_gpio_status("POST_RESET");
        }

        // ── 检查是否有待处理的角色切换 ──
        if (s_requested_role != s_current_role) {
            ESP_LOGI(TAG, "Role switch requested: %d -> %d",
                     (int)s_current_role, (int)s_requested_role);
            hspi_log_gpio_status("PRE_ROLE_SWITCH");
            esp_err_t err = hspi_switch_role_in_task(s_requested_role);
            s_role_switch_result = err;
            s_role_switch_ack = true;
            if (err == ESP_OK) {
                ESP_LOGI(TAG, "Role switch OK");
                hspi_log_gpio_status("POST_ROLE_SWITCH");
            }
        }

        if (s_current_role == HSPI_ROLE_SLAVE) {
            hspi_slave_loop_iteration();
        } else {
            hspi_master_loop_iteration();
        }

        // ponytail: 纯 yield 零延迟，WDT 由 esp_task_wdt_reset 保护
        if (s_current_role == HSPI_ROLE_SLAVE) {
            taskYIELD();
        } else {
            vTaskDelay(10);
        }
    }
}

// ══════════════════════════════════════════════════════════════
// 角色切换（外部 API，通过任务安全切换）
// ══════════════════════════════════════════════════════════════

esp_err_t hspi_set_role(hspi_role_t role)
{
    if (role == s_current_role)
        return ESP_OK;

    if (!s_is_initialized)
        return ESP_ERR_INVALID_STATE;

    s_requested_role = role;
    s_role_switch_ack = false;

    // 等待任务确认切换完成（最長 1s，避开从机 500ms 超时窗口）
    TickType_t start = xTaskGetTickCount();
    while (!s_role_switch_ack &&
           (xTaskGetTickCount() - start) < pdMS_TO_TICKS(SPI_TRANS_TIMEOUT_MS + 500)) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (!s_role_switch_ack) {
        ESP_LOGE(TAG, "Role switch timeout (task unresponsive).");
        return ESP_ERR_TIMEOUT;
    }

    return s_role_switch_result;
}

hspi_role_t hspi_get_role(void)
{
    return s_current_role;
}

// ══════════════════════════════════════════════════════════════
// 公开 API
// ══════════════════════════════════════════════════════════════

esp_err_t hspi_slave_init(void)
{
    // ── 保底输出：printf 直接写 UART0，ESP_LOG 可能被 Arduino 框架静默 ──
    printf("[%s] === HSPI Slave Init Start === (log_version=%s)\r\n",
           TAG, HSPI_LOG_VERSION);
    printf("[%s] SPI_HOST=%d (0=SPI1, 1=SPI2/HSPI, 2=SPI3/VSPI)\r\n", TAG, VSPI_HOST);
    printf("[%s] Pins: MOSI=%d MISO=%d SCLK=%d CS=%d RDY=%d\r\n",
           TAG, HSPI_MOSI_PIN, HSPI_MISO_PIN, HSPI_SCLK_PIN, HSPI_CS_PIN, HSPI_RDY_PIN);
    printf("[%s] MaxLen=%d FrameCheck=%s\r\n",
           TAG, HSPI_MAX_TRANS_LEN,
           HSPI_FRAME_CHECK_ENABLE ? "ON" : "OFF");

    // ── 显式打开 ESP-IDF 日志级别（Arduino 框架下可能被降级） ──
    esp_log_level_set(TAG, ESP_LOG_VERBOSE);
    esp_log_level_set("*", ESP_LOG_INFO);

    if (s_is_initialized) {
        ESP_LOGW(TAG, "hspi_slave_init called but already initialized, skipping.");
        printf("[%s] Already initialized, skip.\r\n", TAG);
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "=== HSPI Slave Init Start ===");
    ESP_LOGI(TAG, "SPI_HOST=%d (0=SPI1, 1=SPI2/HSPI, 2=SPI3/VSPI)", VSPI_HOST);
    ESP_LOGI(TAG, "Pin config: MOSI=%d, MISO=%d, SCLK=%d, CS=%d, RDY=%d",
             HSPI_MOSI_PIN, HSPI_MISO_PIN, HSPI_SCLK_PIN, HSPI_CS_PIN, HSPI_RDY_PIN);
    ESP_LOGI(TAG, "Max transfer len=%d, Frame check=%s",
             HSPI_MAX_TRANS_LEN,
             HSPI_FRAME_CHECK_ENABLE ? "ENABLED" : "DISABLED");

    // ── 记录初始化前 GPIO 状态 ──
    hspi_log_gpio_status("PRE_INIT");

#if HSPI_MISO_DIAG_ENABLE
    // ponytail: HW_TEST 已完成诊断使命，不再阻塞 9s 启动时间。
    // 保留 MISO_DIAG 运行时监控（每 50 次事务打印一次）。
#endif

    // 1. 配置 SPI 总线 (保存用于驱动重建)
    s_buscfg = (spi_bus_config_t){
        .mosi_io_num = HSPI_MOSI_PIN,
        .miso_io_num = HSPI_MISO_PIN,
        .sclk_io_num = HSPI_SCLK_PIN,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = HSPI_MAX_TRANS_LEN,
    };

    s_slvcfg = (spi_slave_interface_config_t){
        .mode = 0, // SPI 模式 0 (CPOL=0, CPHA=0)，需与 STM32 保持一致
        .spics_io_num = HSPI_CS_PIN,
        .queue_size = 3,
        .flags = 0,
    };

    // 主机设备配置（切换角色时使用）
    s_master_devcfg = (spi_device_interface_config_t){
        .mode           = 0,
        .clock_speed_hz = 20 * 1000 * 1000,  // 最高 20 MHz，保证传输速度
        .spics_io_num   = HSPI_CS_PIN,
        .queue_size     = 3,
        .flags          = 0,
    };

    ESP_LOGI(TAG, "Calling spi_slave_initialize(HOST=%d, DMA=SPI_DMA_CH_AUTO)...", VSPI_HOST);
    ESP_LOGI(TAG, "  Bus: MOSI=%d MISO=%d SCLK=%d max_sz=%d",
             s_buscfg.mosi_io_num, s_buscfg.miso_io_num,
             s_buscfg.sclk_io_num, s_buscfg.max_transfer_sz);
    ESP_LOGI(TAG, "  Slave: mode=%d CS=%d queue_size=%d flags=0x%x",
             s_slvcfg.mode, s_slvcfg.spics_io_num, s_slvcfg.queue_size, s_slvcfg.flags);

    esp_err_t ret = spi_slave_initialize(VSPI_HOST, &s_buscfg, &s_slvcfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_slave_initialize FAILED: %s (0x%x)", esp_err_to_name(ret), ret);
        hspi_log_gpio_status("INIT_FAIL");
        return ret;
    }
    ESP_LOGI(TAG, "spi_slave_initialize OK");

    // ── 初始化后 GPIO 状态 ──
    hspi_log_gpio_status("POST_INIT");

    // ── SPI 引脚内部上下拉：防止 STM32 断开后引脚浮空误触发传输 ──
    // CS 上拉最关键：浮空时保持高电平（无效态），避免噪声模拟 CS 低电平启动传输
    // SCLK 下拉：SPI mode 0 空闲态为低电平
    // MOSI 下拉：浮空时读为 0，避免随机数据
    // MISO 上拉：供 STM32 读取，保持确定态
    gpio_set_pull_mode(HSPI_CS_PIN,   GPIO_PULLUP_ONLY);
    gpio_set_pull_mode(HSPI_SCLK_PIN, GPIO_PULLDOWN_ONLY);
    gpio_set_pull_mode(HSPI_MOSI_PIN, GPIO_PULLDOWN_ONLY);
    // ponytail: MISO 由 SPI 从机主动驱动，上下拉会干扰输出驱动，设 FLOATING
    gpio_set_pull_mode(HSPI_MISO_PIN, GPIO_FLOATING);
    ESP_LOGI(TAG, "SPI pin pulls: CS=PULLUP SCLK=PULLDOWN MOSI=PULLDOWN MISO=FLOATING");

    // 2. 配置 RDY 信号线 (GPIO32，项目中从未使用)
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << HSPI_RDY_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);
    gpio_set_level(HSPI_RDY_PIN, 0);
    ESP_LOGI(TAG, "RDY pin (GPIO%d) configured as output, pulled LOW.", HSPI_RDY_PIN);

    // 3. 创建 TX 队列 (256 槽，最大化缓冲 50Hz 传感器突发)
    s_hspi_tx_queue = xQueueCreate(256, sizeof(hspi_tx_packet_t));
    if (s_hspi_tx_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create TX queue.");
        spi_slave_free(VSPI_HOST);
        return ESP_ERR_NO_MEM;
    }
    printf("[DBG_INIT] TX queue created: queue=%p free=%d\n",
           (void*)s_hspi_tx_queue, (int)uxQueueSpacesAvailable(s_hspi_tx_queue));
    ESP_LOGI(TAG, "TX queue created (256 slots, sizeof(packet)=%u).", sizeof(hspi_tx_packet_t));

    // 4. 创建 RX 队列 (5 槽，供 hspi_slave_recv 轮询消费)
    s_hspi_rx_queue = xQueueCreate(5, sizeof(hspi_rx_packet_t));
    if (s_hspi_rx_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create RX queue.");
        vQueueDelete(s_hspi_tx_queue);
        spi_slave_free(VSPI_HOST);
        return ESP_ERR_NO_MEM;
    }
    printf("[DBG_INIT] RX queue created: queue=%p free=%d\n",
           (void*)s_hspi_rx_queue, (int)uxQueueSpacesAvailable(s_hspi_rx_queue));
    ESP_LOGI(TAG, "RX queue created (5 slots, sizeof(packet)=%u).", sizeof(hspi_rx_packet_t));

    // 5. 创建 SPI 双向传输任务（钉在 Core 0，与 Core 1 的传感器 UDP 任务隔离）
    ESP_LOGI(TAG, "Creating hspi_slave_task (stack=4096, prio=5, core=0)...");
    BaseType_t xReturned = xTaskCreatePinnedToCore(hspi_slave_task, "hspi_slave_task", 4096, NULL, 5, NULL, 0);
    if (xReturned != pdPASS) {
        ESP_LOGE(TAG, "Failed to create SPI task (ret=%d).", (int)xReturned);
        vQueueDelete(s_hspi_rx_queue);
        vQueueDelete(s_hspi_tx_queue);
        spi_slave_free(VSPI_HOST);
        return ESP_ERR_NO_MEM;
    }

    s_is_initialized = true;
    ESP_LOGI(TAG, "=== HSPI Slave Init Complete ===");
    ESP_LOGI(TAG, "Pin map: MOSI(GPIO%d) MISO(GPIO%d) SCLK(GPIO%d) CS(GPIO%d) RDY(GPIO%d)",
             HSPI_MOSI_PIN, HSPI_MISO_PIN, HSPI_SCLK_PIN, HSPI_CS_PIN, HSPI_RDY_PIN);
    ESP_LOGI(TAG, "SPI mode=0, max_trans=%d, SPI_HOST=%d, frame_check=%s",
             HSPI_MAX_TRANS_LEN, VSPI_HOST,
             HSPI_FRAME_CHECK_ENABLE ? "ON" : "OFF");

    return ESP_OK;
}

esp_err_t hspi_slave_send(const uint8_t *data, size_t len)
{
    #if HSPI_DATA_MONITOR_ENABLE
    printf("[DBG_SPI] hspi_slave_send: entry len=%u init=%d link=%d queue=%p free=%d enq_ok=%lu\n",
           (unsigned)len, s_is_initialized, s_link_active,
           (void*)s_hspi_tx_queue,
           s_hspi_tx_queue ? (int)uxQueueSpacesAvailable(s_hspi_tx_queue) : -1,
           (unsigned long)s_tx_enqueue_ok);
    #endif

    if (!s_is_initialized) {
        ESP_LOGW(TAG, "hspi_slave_send: not initialized.");
        return ESP_ERR_INVALID_STATE;
    }
    if (data == NULL || len == 0) {
        ESP_LOGW(TAG, "hspi_slave_send: invalid args (data=%p len=%u)", (void*)data, (unsigned)len);
        return ESP_ERR_INVALID_ARG;
    }
#if HSPI_FRAME_CHECK_ENABLE
    if (len > HSPI_FRAME_MAX_PAYLOAD) {
        ESP_LOGE(TAG, "Data length %u exceeds max payload (%u) with frame overhead.",
                 (unsigned)len, HSPI_FRAME_MAX_PAYLOAD);
        return ESP_ERR_INVALID_SIZE;
    }
#else
    if (len > HSPI_MAX_TRANS_LEN) {
        ESP_LOGE(TAG, "Data length %u exceeds max (%u).", (unsigned)len, HSPI_MAX_TRANS_LEN);
        return ESP_ERR_INVALID_SIZE;
    }
#endif

    if (!s_link_active) {
        ESP_LOGW(TAG, "hspi_slave_send: link down, dropping data (len=%u, failures=%u).",
                 (unsigned)len, (unsigned)s_consecutive_failures);
        hspi_log_gpio_status("SEND_LINK_DOWN");
        return ESP_ERR_INVALID_STATE;
    }

#if HSPI_FRAME_CHECK_ENABLE
    size_t frame_len;
    uint8_t *tx_buf = hspi_wrap_frame(data, len, &frame_len);
    if (tx_buf == NULL) {
        ESP_LOGE(TAG, "hspi_slave_send: frame wrap failed (OOM).");
        return ESP_ERR_NO_MEM;
    }
    hspi_tx_packet_t packet = { .data = tx_buf, .len = frame_len };
    ESP_LOGI(TAG, "hspi_slave_send: payload=%u -> frame=%u bytes", (unsigned)len, (unsigned)frame_len);
#else
    uint8_t *tx_buf = malloc(len);
    if (tx_buf == NULL) {
        ESP_LOGE(TAG, "hspi_slave_send: malloc(%u) failed.", (unsigned)len);
        return ESP_ERR_NO_MEM;
    }
    memcpy(tx_buf, data, len);

    hspi_tx_packet_t packet = { .data = tx_buf, .len = len };
    ESP_LOGI(TAG, "hspi_slave_send: len=%u, queue free=%d",
             (unsigned)len, (int)uxQueueSpacesAvailable(s_hspi_tx_queue));
#endif

    // ponytail: 入队 2ms 微等，兼顾非阻塞与短暂等待队列排空
    BaseType_t xStatus = xQueueSend(s_hspi_tx_queue, &packet, pdMS_TO_TICKS(2));
    if (xStatus != pdPASS) {
        // 队列满：丢弃最旧数据包，为新数据腾空间（最新数据最有价值）
        hspi_tx_packet_t old_pkt;
        if (xQueueReceive(s_hspi_tx_queue, &old_pkt, 0) == pdTRUE) {
            free(old_pkt.data);
        }
        xStatus = xQueueSend(s_hspi_tx_queue, &packet, 0);
        if (xStatus != pdPASS) {
            free(tx_buf);
            return ESP_ERR_TIMEOUT;
        }
    }

    s_tx_enqueue_ok++;
    // RDY 由 hspi_slave_task 循环统一管理（确保 LOW→HIGH 跳变沿）
    ESP_LOGI(TAG, "hspi_slave_send: queued OK (len=%u, total_ok=%lu)", (unsigned)len, (unsigned long)s_tx_enqueue_ok);
    return ESP_OK;
}

void hspi_slave_register_rx_callback(hspi_rx_callback_t cb)
{
    s_rx_callback = cb;
    ESP_LOGI(TAG, "RX callback %sregistered (%p).",
             (cb != NULL) ? "" : "un", (void*)cb);
}

void hspi_slave_request_recovery(void)
{
    if (!s_is_initialized) {
        ESP_LOGW(TAG, "Recovery requested but not initialized.");
        return;
    }
    if (s_recovery_requested) {
        ESP_LOGW(TAG, "Recovery already requested, ignoring duplicate.");
        return;
    }
    s_recovery_requested = true;
    ESP_LOGI(TAG, "Recovery requested by external module. (link_active=%d, failures=%u)",
             s_link_active, (unsigned)s_consecutive_failures);
}

size_t hspi_slave_recv(uint8_t *buf, size_t max_len, uint32_t timeout_ms)
{
    if (!s_is_initialized) {
        ESP_LOGW(TAG, "hspi_slave_recv: not initialized.");
        return 0;
    }
    if (buf == NULL || max_len == 0) {
        ESP_LOGW(TAG, "hspi_slave_recv: invalid args (buf=%p max_len=%u)", (void*)buf, (unsigned)max_len);
        return 0;
    }

    hspi_rx_packet_t rx_pkt;
    TickType_t ticks = (timeout_ms == 0) ? 0 : pdMS_TO_TICKS(timeout_ms);

    if (xQueueReceive(s_hspi_rx_queue, &rx_pkt, ticks) != pdTRUE) {
        if (timeout_ms > 0) {
            ESP_LOGD(TAG, "hspi_slave_recv: timeout (%ums), no data.", timeout_ms);
        }
        return 0;
    }

    size_t copy_len = (rx_pkt.len < max_len) ? rx_pkt.len : max_len;
    memcpy(buf, rx_pkt.data, copy_len);
    free(rx_pkt.data);

    ESP_LOGI(TAG, "hspi_slave_recv: %u bytes (queued len=%u)", (unsigned)copy_len, (unsigned)rx_pkt.len);
    return copy_len;
}

bool hspi_slave_is_link_active(void)
{
    bool active = s_is_initialized && s_link_active;
    return active;
}

void hspi_slave_reset(void)
{
    if (!s_is_initialized) {
        ESP_LOGW(TAG, "hspi_slave_reset: not initialized.");
        return;
    }

    ESP_LOGW(TAG, "=== HSPI slave reset requested ===");
    ESP_LOGI(TAG, "  state before reset: link_active=%d failures=%u recovery=%d",
             s_link_active, (unsigned)s_consecutive_failures, s_recovery_requested);
    hspi_log_gpio_status("PRE_RESET");

    s_consecutive_failures = 0;
    s_link_active = true;
    s_recovery_requested = false;

    // 不直接操作队列，委托给 hspi_slave_task 上下文安全执行
    s_reset_requested = true;

    ESP_LOGI(TAG, "=== HSPI slave reset deferred to task ===");
}
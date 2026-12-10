#include "spi.h"
#include "swo.h"
#include <string.h>
#include <stdio.h>
#include <Arduino.h>
#include "FreeRTOS.h"
#include "task.h"

#define SPI_RECV_INTERVAL_MS    16   // ~62.5Hz, 满足 60Hz 需求
#define SPI_RECV_LEN            128  // ponytail: 传感器包 74B+，扩充到 128B 完整接收
#define SPI_RECV_TASK_PRIO      1
#define SPI_RECV_TASK_STACK     256  // 1KB 足够: test_buf/SpiRequest_t 均为 static, 栈峰值 <600B

/* 日志抽样：每 N 帧打印一次；60 帧 @60Hz ≈ 1 次/秒 */
#define SPI_LOG_SAMPLE_RATE     60
#define SPI_LOG_DUMP_MAX        128  // 单帧最多 dump 的字节数（行缓冲 = 3*128+48）
#define SPI_LOG_TASK_PRIO       0   // 后台最低优先级
#define SPI_LOG_TASK_STACK      512  // ponytail: Log.printf 内部 512B 缓冲 + vsnprintf，256 words 会溢出

static TaskHandle_t s_task      = NULL;
static TaskHandle_t s_log_task  = NULL;

/* 接收任务静态栈/TCB: 不占 configTOTAL_HEAP_SIZE, 占用在链接期确定 */
static StackType_t  s_recv_stack[SPI_RECV_TASK_STACK];
static StaticTask_t s_recv_tcb;

/* ---- 共享接收状态（由回调写入，日志任务读取）---- */
static struct {
    uint8_t  data[SPI_BUF_SIZE];
    uint16_t len;
    uint32_t seq;       // 总接收帧数
} s_rx;

/* ===================================================================
 * FPU 计算拆分预留
 *
 * 当前版本仅占位，后续在此处将原始传感器数据拆分为各计算单元：
 *   - 陀螺仪/加速度计数据解析
 *   - 姿态解算 (Mahony/Madgwick)
 *   - 电机控制量计算 (PID)
 * =================================================================== */
static void spi_received_process(const uint8_t *data, uint16_t len)
{
    // ponytail: 仅保存最新帧到共享区供日志任务抽样，FPU 计算后续接入
    s_rx.len = (len > SPI_BUF_SIZE) ? SPI_BUF_SIZE : len;
    memcpy(s_rx.data, data, s_rx.len);
    s_rx.seq++;

    /* 触发 FreeRTOS 拆解任务 (get_spi.cpp): 前缀验证 + 全局变量赋值 */
    get_spi_submit(data, len);
}

/* SPI 完成回调：在 vSpiSendTask 上下文中调用 */
static void spi_received_callback(SpiStatus_t status, const uint8_t *rx_data, uint16_t len)
{
    if (status != SPI_STATUS_OK || rx_data == NULL || len == 0)
        return;

    spi_received_process(rx_data, len);
}

/* ---- 60Hz SPI 轮询任务 ---- */
static void spi_received_task(void *arg)
{
    (void)arg;

    /* ponytail: 大结构体/缓冲区 static 防栈溢出 */
    static uint8_t test_buf[SPI_BUF_SIZE];
    static SpiRequest_t req;
    static uint32_t s_seq = 0;

    /* 等待 SPI 链路就绪 */
    vTaskDelay(pdMS_TO_TICKS(1000));

    for (;;)
    {
        if (!SPI_IsLinkHealthy())
        {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        /* ── SPI 发送测试：构造 32 字节测试帧 ── */
        memset(test_buf, 0, SPI_RECV_LEN);
        int off = 0;
        off += snprintf((char *)test_buf + off, SPI_RECV_LEN - off,
                        "ST%d ", (int)(s_seq++ % 1000));
        /* 剩余字节填空格以保证接收端可读 */
        for (int i = off; i < (int)SPI_RECV_LEN; i++)
            test_buf[i] = ' ';

        memset(&req, 0, sizeof(req));
        req.len         = SPI_RECV_LEN;
        req.role        = SPI_ROLE_MASTER_RX;
        req.rx_callback = spi_received_callback;
        memcpy(req.tx_data, test_buf, req.len);

        /* 非阻塞入队；队列满则跳过本轮 */
        SpiStatus_t ret = SPI_SendAsync(&req, 0);
        if (ret != SPI_STATUS_OK)
        {
            /* 队列满或链路问题，静默跳过 */
        }

        vTaskDelay(pdMS_TO_TICKS(SPI_RECV_INTERVAL_MS));
    }
}

/* ---- 日志抽样任务（低优先级，防刷屏）---- */
static void spi_log_task(void *arg)
{
    (void)arg;
    uint32_t last_seq = 0;

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(500));   // 每 500ms 检查一次

        uint32_t cur_seq = s_rx.seq;
        if (cur_seq - last_seq < SPI_LOG_SAMPLE_RATE)
            continue;

        last_seq = cur_seq;

        /* ponytail: 原为逐字节 Log.printf（每字节一次调用：慢且行内会被插断），
           改为整行拼好后单次输出；dump 上限按传感器包 128B 设计。 */
        {
            char line[SPI_LOG_DUMP_MAX * 3 + 48];
            static const char hexd[] = "0123456789ABCDEF";
            int pos = snprintf(line, sizeof(line),
                               "[SPI_RX] seq=%lu len=%u data=",
                               (unsigned long)cur_seq, (unsigned)s_rx.len);
            if (pos < 0) pos = 0;

            uint16_t dump_len = (s_rx.len > SPI_LOG_DUMP_MAX) ? SPI_LOG_DUMP_MAX : s_rx.len;
            for (uint16_t i = 0; i < dump_len && (size_t)pos + 4 < sizeof(line); i++)
            {
                if (i > 0) line[pos++] = ' ';
                line[pos++] = hexd[s_rx.data[i] >> 4];
                line[pos++] = hexd[s_rx.data[i] & 0x0F];
            }
            line[pos] = '\0';
            Log.println(line);

            if (s_rx.len > dump_len)
                Log.println("... (truncated)");
        }
    }
}

void spi_received_start(void)
{
    if (s_task != NULL) return;

    s_task = xTaskCreateStatic(spi_received_task, "spi_recv",
                               SPI_RECV_TASK_STACK, NULL,
                               SPI_RECV_TASK_PRIO, s_recv_stack, &s_recv_tcb);

    xTaskCreate(spi_log_task, "spi_log",
                SPI_LOG_TASK_STACK, NULL,
                SPI_LOG_TASK_PRIO, &s_log_task);

    get_spi_start();  // 启动 SPI 数据拆解任务
}

void spi_received_stop(void)
{
    if (s_log_task != NULL)
    {
        vTaskDelete(s_log_task);
        s_log_task = NULL;
    }
    if (s_task != NULL)
    {
        vTaskDelete(s_task);
        s_task = NULL;
    }
    get_spi_stop();  // 停止 SPI 数据拆解任务
}

/*
 * SPI 传感器数据拆解 (get_spi)
 * - 仅数据获取与拆解, 不含任何计算
 * - 前缀验证: 前两位必须为 0x53 0x52, 否则不进入拆解流程
 * - 拆解在独立 FreeRTOS 任务中完成, 由 SPI 接收回调触发
 * - 结果写入全局结构体 g_spi_sensor, 供其它函数引用
 * - 任务与队列动态分配内存, 数据上限=整帧 72B
 */
#include "spi.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <string.h>
#include <Arduino.h>

/* ponytail: spi.h 中 GET_SPI_LOGI 走裸 printf → 调试UART(USART1), USB CDC monitor 不可见。
 * 此处重定向到 Log.printf(与 spi_received.cpp 等可见日志一致), 开关仍由 GET_SPI_LOG_ENABLE 控制。 */
#undef GET_SPI_LOGI
#if GET_SPI_LOG_ENABLE
  #define GET_SPI_LOGI(...)  Log.printf(__VA_ARGS__)
#else
  #define GET_SPI_LOGI(...)  ((void)0)
#endif

/* ── 任务/队列配置 (动态分配, 设定最大值) ── */
#define GET_SPI_QUEUE_LEN   2     /* 队列深度上限: 缓存 2 帧, 满则丢帧 */
#define GET_SPI_TASK_PRIO   1
#define GET_SPI_TASK_STACK  512   /* words; xTaskCreate 动态分配栈 */

/* 抽样显示任务: 每秒 1 次, 后台最低优先级
 * ponytail: 栈必须 ≥512w — 单次 printf 含 16 个 %ld 长格式需较大栈,
 *           256w(1KB) 会栈溢出 → 开机 ~2s 卡死(第二次打印时) */
#define GET_SPI_LOG_TASK_PRIO   0
#define GET_SPI_LOG_TASK_STACK  512

/* 队列消息: 数据上限=整帧 72B */
typedef struct {
    uint8_t  data[GET_SPI_FRAME_LEN];
    uint16_t len;
} GetSpiMsg_t;

static TaskHandle_t  s_task     = NULL;
static TaskHandle_t  s_log_task = NULL;
static QueueHandle_t s_queue    = NULL;

/* 解析结果全局变量 */
SpiSensorData_t g_spi_sensor;

static_assert(sizeof(SpiSensorData_t) == GET_SPI_PAYLOAD_LEN,
              "SpiSensorData_t 布局与 70B 载荷不一致");

/* ── 前缀验证 + 最快拆解 ── */
static void get_spi_parse(const uint8_t *data, uint16_t len)
{
    /* 前缀验证: 前两位必须是 0x53 0x52, 否则不进入拆解流程 */
    if (len < GET_SPI_FRAME_LEN)
    {
        GET_SPI_LOGI("len=%u<%d drop\n", (unsigned)len, GET_SPI_FRAME_LEN);
        return;
    }
    if (data[0] != GET_SPI_PREFIX0 || data[1] != GET_SPI_PREFIX1)
    {
        return;  /* 前缀不符合: 静默丢弃, 不打印避免刷屏 */
    }

    /* 最快拆解: 载荷布局与全局结构体一一对应, 单次 memcpy 完成 70B 赋值 */
    memcpy(&g_spi_sensor, data + GET_SPI_PREFIX_LEN, sizeof(g_spi_sensor));
    /* 变量显示由 get_spi_log_task 每秒抽样 1 次, 此处不打印避免 60Hz 刷屏 */
}

/* ── FreeRTOS 拆解任务 ── */
static void get_spi_task(void *arg)
{
    (void)arg;
    GetSpiMsg_t msg;

    for (;;)
    {
        if (xQueueReceive(s_queue, &msg, portMAX_DELAY) == pdPASS)
            get_spi_parse(msg.data, msg.len);
    }
}

/* ── 抽样显示任务: 每秒 1 次打印解析后变量 ──
 * 拆解偏移(载荷, 共 70B, 前缀 53 52 之后):
 *   [0] marker_imu | [1..12] accel[3] | [13..24] gyro[3] |
 *   [25..40] orientation[4] | [41] marker_gps | [42..49] lat |
 *   [50..57] lon | [58..65] alt | [66..69] gps_status
 * STM32 Arduino 不支持 %f, 整数放大显示 (见 spi_test.cpp 惯例), 换算:
 *   acc/gyr ÷100 = g / °/s;  quat ÷1000;  lat/lon ÷1e7 = 度;  alt ÷100 = 米
 * 例: acc=(0,0,2) → (0.00,0.00,0.02)g;  lat=443894901 → 44.3894901° */
static void get_spi_log_task(void *arg)
{
    (void)arg;

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
        GET_SPI_LOGI("acc=(%ld,%ld,%ld) gyr=(%ld,%ld,%ld) quat=(%ld,%ld,%ld,%ld)\n"
                     "       lat=%ld lon=%ld alt=%ld st=%ld imu=%02X gps=%02X heap_free=%lu\n",
                     (long)(g_spi_sensor.accel[0] * 100.0f),
                     (long)(g_spi_sensor.accel[1] * 100.0f),
                     (long)(g_spi_sensor.accel[2] * 100.0f),
                     (long)(g_spi_sensor.gyro[0] * 100.0f),
                     (long)(g_spi_sensor.gyro[1] * 100.0f),
                     (long)(g_spi_sensor.gyro[2] * 100.0f),
                     (long)(g_spi_sensor.orientation[0] * 1000.0f),
                     (long)(g_spi_sensor.orientation[1] * 1000.0f),
                     (long)(g_spi_sensor.orientation[2] * 1000.0f),
                     (long)(g_spi_sensor.orientation[3] * 1000.0f),
                     (long)(g_spi_sensor.latitude  * 10000000.0),
                     (long)(g_spi_sensor.longitude * 10000000.0),
                     (long)(g_spi_sensor.altitude  * 100.0),
                     (long)g_spi_sensor.gps_status,
                     g_spi_sensor.marker_imu,
                     g_spi_sensor.marker_gps,
                     (unsigned long)xPortGetFreeHeapSize());
    }
}

/* SPI 接收回调触发: 原始数据进拆解队列 */
void get_spi_submit(const uint8_t *data, uint16_t len)
{
    if (s_queue == NULL || data == NULL || len == 0)
        return;

    GetSpiMsg_t msg;
    uint16_t n = (len > GET_SPI_FRAME_LEN) ? GET_SPI_FRAME_LEN : len;
    memcpy(msg.data, data, n);
    msg.len = n;

    xQueueSend(s_queue, &msg, 0);   /* 非阻塞, 队列满则丢帧 */
}

void get_spi_start(void)
{
    if (s_task != NULL)
        return;

    s_queue = xQueueCreate(GET_SPI_QUEUE_LEN, sizeof(GetSpiMsg_t));
    BaseType_t r1 = xTaskCreate(get_spi_task, "get_spi", GET_SPI_TASK_STACK, NULL,
                                GET_SPI_TASK_PRIO, &s_task);
    BaseType_t r2 = xTaskCreate(get_spi_log_task, "get_spi_log", GET_SPI_LOG_TASK_STACK, NULL,
                                GET_SPI_LOG_TASK_PRIO, &s_log_task);

    /* 诊断: 任务/队列创建失败(FreeRTOS 无 malloc failed hook, 失败静默) */
    if (s_queue == NULL || r1 != pdPASS || r2 != pdPASS)
    {
        GET_SPI_LOGI("start FAIL q=%d r1=%d r2=%d heap_free=%lu\n",
                     s_queue != NULL, r1 == pdPASS, r2 == pdPASS,
                     (unsigned long)xPortGetFreeHeapSize());
    }
}

void get_spi_stop(void)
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
    if (s_queue != NULL)
    {
        vQueueDelete(s_queue);
        s_queue = NULL;
    }
}

#include "system.h"
#include "io.h"

#define MOVE_MIN_INTERVAL_MS  20    /* 限频 50 Hz */
#define MOVE_QUEUE_LEN         5    /* 缓冲深度 */

typedef struct {
    float speed;
    float speed_x;
    float speed_y;
    float steering;
} MoveCmd_t;

static QueueHandle_t  s_move_queue = NULL;
static TaskHandle_t   s_move_task  = NULL;
static uint32_t       s_last_move_ms = 0;   /* 仅 Core 0 写入 */

static void move_control_task(void *pvParameters)
{
    (void)pvParameters;
    MoveCmd_t cmd;

    while (1) {
        /* 阻塞等待，100ms 超时以便检测停止标志（暂未实现优雅退出） */
        if (xQueueReceive(s_move_queue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE) {
            continue;
        }

        /* ── 2a. 限频检查 ── */
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        if (now_ms - s_last_move_ms < MOVE_MIN_INTERVAL_MS) {
            continue;   /* 限频丢弃，静默 */
        }

        /* ── 2b. UART 连接检查 ── */
        if (Uart_Connected_Flag == 0) {
            continue;   /* UART 未连接，静默丢弃 */
        }

        /* ── 2c. 打包为 16 字节 payload ── */
        uint8_t payload[16];
        memcpy(payload,       &cmd.speed,    4);
        memcpy(payload + 4,   &cmd.speed_x,  4);
        memcpy(payload + 8,   &cmd.speed_y,  4);
        memcpy(payload + 12,  &cmd.steering, 4);

        /* ── 2d. 互斥发送 ── */
        if (io_send_mutex != NULL) {
            if (xSemaphoreTake(io_send_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                io_SendPacket_Min(CMD_MOVE, payload, sizeof(payload));
                xSemaphoreGive(io_send_mutex);
            }
        } else {
            io_SendPacket_Min(CMD_MOVE, payload, sizeof(payload));
        }

        s_last_move_ms = now_ms;
    }
}

const char *move_control_send(float speed, float speed_x, float speed_y, float steering)
{
    /* 自动初始化（首次调用时创建队列和 Core 0 任务） */
    if (s_move_queue == NULL) {
        move_control_init();
        if (s_move_queue == NULL) {
            return "not_initialized";
        }
    }

    MoveCmd_t cmd = { speed, speed_x, speed_y, steering };

    if (xQueueSend(s_move_queue, &cmd, 0) != pdTRUE) {
        return "rate_limited";   /* 队列满 = 消费端来不及处理 */
    }

    return "ok";   /* 已入队，等待 Core 0 处理 */
}


void move_control_init(void)
{
    if (s_move_queue != NULL) {
        return;   /* 重复调用安全 */
    }

    s_move_queue = xQueueCreate(MOVE_QUEUE_LEN, sizeof(MoveCmd_t));
    if (s_move_queue == NULL) {
        return;
    }

    xTaskCreatePinnedToCore(
        move_control_task,
        "MoveCtrlTask",
        2048,
        NULL,
        1,
        &s_move_task,
        0   /* Core 0 */
    );
}

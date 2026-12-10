/*
 * UART 控制指令拆解 (uart_control)
 * - 长期运行的 FreeRTOS 任务: 观察 UART 解析任务 (io_RxHandler / Protocol_ParseByte) 产出的包
 * - 针对 CMD_MOVE (0x22): 帧头/长度/校验由状态机完成(除校验), 此处只拆纯载荷
 * - 载荷 16B = speed/speed_x/speed_y/steering 各 float(4B), 逐字段单浮点 memcpy 赋全局
 *   g_uart_move 的 4 个子项 (全局访问见 io.h: extern UartMoveData_t g_uart_move)
 * - 镜像 get_spi.cpp 范式: 生产者 submit 入队 → 任务阻塞接收 → 拆解赋全局 → start/stop 管理
 */
#include "open_calc.h"
#include "io.h"
#include "motor_test.h"
#if OPEN_CTRL_MAIN
#include "motion/cmd_motion_control.h"
#endif
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <string.h>
#include <Arduino.h>
#include "swo.h"

/* ponytail: io.h 中 UART_CTRL_LOGI 走裸 printf → 调试UART(USART1), USB CDC monitor 不可见。
 * 此处重定向到 Log.printf (与 get_spi.cpp 等可见日志一致), 开关仍由 UART_CTRL_LOG_ENABLE 控制。 */
#undef UART_CTRL_LOGI
#if UART_CTRL_LOG_ENABLE
  #define UART_CTRL_LOGI(...)  Log.printf(__VA_ARGS__)
#else
  #define UART_CTRL_LOGI(...)  ((void)0)
#endif

/* ── 任务/队列配置 (动态分配) ── */
#define UART_CTRL_QUEUE_LEN   2   /* 队列深度: 缓存 2 帧, 满则丢帧 */
#define UART_CTRL_TASK_PRIO   1
/* ponytail: 栈必须 ≥512w — parse 内 Log.printf 含 4 个 %ld 格式需较大栈,
 *           256w(1KB) 会栈溢出 → 连续发送后任务/全局卡死 (见 get_spi.cpp 同类注释) */
#define UART_CTRL_TASK_STACK  512 /* words; xTaskCreate 动态分配栈 */

static TaskHandle_t  s_task  = NULL;
static QueueHandle_t s_queue = NULL;

/* 解析结果全局变量 */
UartMoveData_t g_uart_move;

/* 最后一条有效 CMD_MOVE 时刻: 上位机松手后不再发帧, 控制层靠它超时停车 */
volatile uint32_t g_last_move_cmd_tick = 0;

/* 拆解: 载荷 16B 按 4 个单浮点字段逐项 memcpy, 分别赋值到全局 g_uart_move 的 4 个子项 */
static void uart_control_parse(const Protocol_Packet_t *pkt)
{
    if (pkt->cmd != CMD_MOVE)
        return;
    if (pkt->length != UART_MOVE_PAYLOAD_LEN)
    {
        UART_CTRL_LOGI("parse: len=%u != %d, drop\n",
                       (unsigned)pkt->length, UART_MOVE_PAYLOAD_LEN);
        return; /* 长度不符: 静默丢弃 */
    }

    memcpy(&g_uart_move.speed,    pkt->data + 0,  sizeof(float));
    memcpy(&g_uart_move.speed_x,  pkt->data + 4,  sizeof(float));
    memcpy(&g_uart_move.speed_y,  pkt->data + 8,  sizeof(float));
    memcpy(&g_uart_move.steering, pkt->data + 12, sizeof(float));

    /* 有效帧才刷新: 上位机松手后不再发帧, 由 mc_step 按超时归零 */
    g_last_move_cmd_tick = HAL_GetTick();

#if OPEN_CTRL_MAIN
    /* 正式链路: 4 字段提交给 cmd_motion_control, 由 motorcontrol 10ms 任务推进
     * (ABS/稳定/差速 → motorA/motorB/motorC) */
    {
        CmdMotionInput_t in;

        in.speed    = g_uart_move.speed;
        in.speed_x  = g_uart_move.speed_x;
        in.speed_y  = g_uart_move.speed_y;
        in.steering = g_uart_move.steering;
        cmd_motion_control_submit(&in);
    }
#endif
#if OPEN_CTRL_OPENLOOP
    /* 副级开环: 事件驱动 speed_y → motorA (见 motor_test.cpp) */
    MOTOR_TEST_ON_MOVE(&g_uart_move);
#endif

    /* STM32 Arduino 不支持 %f, 整数放大显示 (见 get_spi.cpp / spi_test.cpp 惯例): ×100 = 两位小数 */
    UART_CTRL_LOGI("parse: speed=%ld x=%ld y=%ld steer=%ld (÷100)\n",
                   (long)(g_uart_move.speed    * 100.0f),
                   (long)(g_uart_move.speed_x  * 100.0f),
                   (long)(g_uart_move.speed_y  * 100.0f),
                   (long)(g_uart_move.steering * 100.0f));
}

/* ── FreeRTOS 拆解任务: 长期运行, 阻塞等待队列 ── */
static void uart_control_task(void *arg)
{
    (void)arg;
    Protocol_Packet_t pkt;

    for (;;)
    {
        if (xQueueReceive(s_queue, &pkt, portMAX_DELAY) == pdPASS)
            uart_control_parse(&pkt);
    }
}

/* UART 解析分发触发: 有效 CMD_MOVE 包进拆解队列 */
void uart_control_submit(const Protocol_Packet_t *pkt)
{
    if (s_queue == NULL || pkt == NULL)
        return;

    if (xQueueSend(s_queue, pkt, 0) != pdPASS) /* 非阻塞, 队列满则丢帧 */
        UART_CTRL_LOGI("submit: queue full, drop frame\n");
}

void uart_control_start(void)
{
    if (s_task != NULL)
        return;

    s_queue = xQueueCreate(UART_CTRL_QUEUE_LEN, sizeof(Protocol_Packet_t));
    BaseType_t r = xTaskCreate(uart_control_task, "uart_ctrl",
                               UART_CTRL_TASK_STACK, NULL,
                               UART_CTRL_TASK_PRIO, &s_task);

    /* 创建失败(堆不足): 清理句柄, 后续 submit 因 s_queue==NULL 直接跳过 */
    if (s_queue == NULL || r != pdPASS)
    {
        s_task = NULL;
        UART_CTRL_LOGI("start: queue/task create FAILED\n");
    }
    else
    {
        UART_CTRL_LOGI("start: ok\n");
    }
}

void uart_control_stop(void)
{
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
    UART_CTRL_LOGI("stop: done\n");
}

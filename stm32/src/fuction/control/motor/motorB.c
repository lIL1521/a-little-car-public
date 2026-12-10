/*
 * motorB (右电机) 独立控制实现
 * - 方向: PD13 GPIO_OUT (1=正转, 0=反转/停)
 * - PWM:  PD15 = TIM4_CH4 (AF2), 21kHz
 * - FreeRTOS: 独立任务 + 命令队列, 周期取 g_fp_out.motor_r 入队消费
 * - 共享硬件 (TIM4/ADC1/GPIOD) 定义在 motorA.c, 此处引用
 */
#include "motorB.h"
#include "motorA.h"
#include "calc/fp_calc.h"
#include "open_calc.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "stm32f4xx_hal.h"

#if OPEN_MOTOR_B

/* ── 引脚定义 ── */
#define MOTOR_B_DIR_PIN    GPIO_PIN_13
#define MOTOR_B_PWM_PIN    GPIO_PIN_15
#define MOTOR_DIR_PORT     GPIOD

/* ── motorB 专属 ── */
void motorB_init(void)
{
    motor_hw_init();
    g_motor_status_b.hw_ok = motor_hw_ready();
}

void motorB_set(float duty)
{
    if (!motor_hw_ready())
        return;

    if (duty >  1.0f) duty =  1.0f;
    if (duty < -1.0f) duty = -1.0f;

    /* 方向脚: 正=1, 反/零=0 */
    HAL_GPIO_WritePin(MOTOR_DIR_PORT, MOTOR_B_DIR_PIN,
                      (duty > 0.0f) ? GPIO_PIN_SET : GPIO_PIN_RESET);

    motor_pwm_set(TIM_CHANNEL_4, duty);
    g_motor_status_b.duty = duty;
}

void motorB_stop(void)
{
    motorB_set(0.0f);
}

/* ── FreeRTOS: 命令队列 + 独立任务 ── */
#define MOTOR_B_TASK_STACK   192   /* words */
#define MOTOR_B_TASK_PRIO    1
#define MOTOR_B_PERIOD_MS    10
#define MOTOR_B_QUEUE_LEN    4

static TaskHandle_t  s_task_b = NULL;
static QueueHandle_t s_queue_b = NULL;

static void motorB_task(void *arg)
{
    (void)arg;
    MotorCmd_t cmd;

    for (;;)
    {
        /* 生产: g_fp_out.motor_r 打包入队 (覆写旧帧, 保最新) */
        MotorCmd_t fresh = { .duty = g_fp_out.motor_r };
        (void)xQueueOverwrite(s_queue_b, &fresh);

        /* 消费: 取最新命令施加到硬件 */
        if (xQueuePeek(s_queue_b, &cmd, pdMS_TO_TICKS(MOTOR_B_PERIOD_MS)) == pdTRUE)
            motorB_set(cmd.duty);

        vTaskDelay(pdMS_TO_TICKS(MOTOR_B_PERIOD_MS));
    }
}

void motorB_start(void)
{
    motorB_init();
    if (!motor_hw_ready() || s_task_b != NULL)
        return;

    /* 堆分配: 队列 + 任务 TCB/栈来自 FreeRTOS 堆, 需确认 configTOTAL_HEAP_SIZE 余量 */
    if (s_queue_b == NULL)
    {
        s_queue_b = xQueueCreate(MOTOR_B_QUEUE_LEN, sizeof(MotorCmd_t));
        if (s_queue_b == NULL)
            return;
    }

    if (xTaskCreate(motorB_task, "motB", MOTOR_B_TASK_STACK, NULL,
                    MOTOR_B_TASK_PRIO, &s_task_b) != pdPASS)
        s_task_b = NULL;
}

void motorB_stop_task(void)
{
    if (s_task_b != NULL)
    {
        vTaskDelete(s_task_b);
        s_task_b = NULL;
    }
    motorB_stop();
}

#else /* !OPEN_MOTOR_B */

/* 未接入: 不产生代码, 调用方若忘关宏会在链接期暴露 (优于静默驱动空引脚) */
typedef int motorb_unused_t;

#endif /* OPEN_MOTOR_B */
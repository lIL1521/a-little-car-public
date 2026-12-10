/*
 * motorA (左电机) 独立控制实现
 * - 方向: PD12 GPIO_OUT (1=正转, 0=反转/停)
 * - PWM:  PD14 = TIM4_CH3 (AF2), 21kHz
 * - FreeRTOS: 独立任务 + 命令队列, 周期取 g_fp_out.motor_l 入队消费
 * - 共享硬件 (TIM4/ADC1/GPIOD) 由本文件定义, motorB.c 引用
 */
#include "motorA.h"
#include "motorB.h"
#include "calc/fp_calc.h"
#include "open_calc.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "stm32f4xx_hal.h"
#include <math.h>

/* ── 引脚定义 ── */
#define MOTOR_A_DIR_PIN    GPIO_PIN_12
#define MOTOR_B_DIR_PIN    GPIO_PIN_13   /* motorB 方向脚, 共享初始化用 */
#define MOTOR_A_PWM_PIN    GPIO_PIN_14
#define MOTOR_B_PWM_PIN    GPIO_PIN_15   /* motorB PWM 脚, 共享初始化用 */
#define MOTOR_PWM_PORT     GPIOD
#define MOTOR_PWM_AF       GPIO_AF2_TIM4

#define MOTOR_ADC_PIN      GPIO_PIN_4
#define MOTOR_ADC_PORT     GPIOC

/* ── 共享硬件 (motorB.c 引用) ── */
TIM_HandleTypeDef    s_motor_htim4;
static ADC_HandleTypeDef    s_hadc1;
static bool                 s_hw_ready = false;

volatile MotorStatus_t g_motor_status_a;
volatile MotorStatus_t g_motor_status_b;

/* ── 共享硬件初始化 (幂等): GPIOD + TIM4 CH3/CH4 + ADC1 ── */
bool motor_hw_init(void)
{
    if (s_hw_ready)
        return true;

    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_TIM4_CLK_ENABLE();
    __HAL_RCC_ADC1_CLK_ENABLE();

    /* 方向脚 PD12/PD13: 推挽输出, 初始低 (停止)
     * 只初始化实际接入的电机; 未接入的那一路保持复位态, 不占引脚 */
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
#if OPEN_MOTOR_A
    gpio.Pin = MOTOR_A_DIR_PIN;
    HAL_GPIO_Init(MOTOR_PWM_PORT, &gpio);
    HAL_GPIO_WritePin(MOTOR_PWM_PORT, MOTOR_A_DIR_PIN, GPIO_PIN_RESET);
#endif
#if OPEN_MOTOR_B
    gpio.Pin = MOTOR_B_DIR_PIN;
    HAL_GPIO_Init(MOTOR_PWM_PORT, &gpio);
    HAL_GPIO_WritePin(MOTOR_PWM_PORT, MOTOR_B_DIR_PIN, GPIO_PIN_RESET);
#endif

    /* PWM 脚 PD14/PD15: 复用推挽 (同样只配已接入的那一路) */
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Alternate = MOTOR_PWM_AF;
#if OPEN_MOTOR_A
    gpio.Pin = MOTOR_A_PWM_PIN;
    HAL_GPIO_Init(MOTOR_PWM_PORT, &gpio);
#endif
#if OPEN_MOTOR_B
    gpio.Pin = MOTOR_B_PWM_PIN;
    HAL_GPIO_Init(MOTOR_PWM_PORT, &gpio);
#endif

    /* TIM4 CH3/CH4 PWM: 84MHz / 4 / 1000 = 21kHz (拉高出人耳可听区, 消啸叫) */
    s_motor_htim4.Instance               = TIM4;
    s_motor_htim4.Init.Prescaler         = 4 - 1;
    s_motor_htim4.Init.CounterMode       = TIM_COUNTERMODE_UP;
    s_motor_htim4.Init.Period            = MOTOR_PWM_PERIOD - 1;
    s_motor_htim4.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    if (HAL_TIM_PWM_Init(&s_motor_htim4) != HAL_OK)
        return false;

    TIM_OC_InitTypeDef oc = {0};
    oc.OCMode     = TIM_OCMODE_PWM1;
    oc.Pulse      = 0;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
#if OPEN_MOTOR_A
    if (HAL_TIM_PWM_ConfigChannel(&s_motor_htim4, &oc, TIM_CHANNEL_3) != HAL_OK)
        return false;
#endif
#if OPEN_MOTOR_B
    if (HAL_TIM_PWM_ConfigChannel(&s_motor_htim4, &oc, TIM_CHANNEL_4) != HAL_OK)
        return false;
#endif
#if OPEN_MOTOR_A
    if (HAL_TIM_PWM_Start(&s_motor_htim4, TIM_CHANNEL_3) != HAL_OK)
        return false;
#endif
#if OPEN_MOTOR_B
    if (HAL_TIM_PWM_Start(&s_motor_htim4, TIM_CHANNEL_4) != HAL_OK)
        return false;
#endif

    /* ADC1 IN14 (PC4): 仅 motor_adc 开启时占用; 两个宏都关时 PC4 保持释放 */
#if !OPEN_SENSOR_ADC_POWER && OPEN_SENSOR_ADC_MOTOR
    gpio.Pin  = MOTOR_ADC_PIN;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(MOTOR_ADC_PORT, &gpio);

    s_hadc1.Instance                   = ADC1;
    s_hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4;
    s_hadc1.Init.Resolution            = ADC_RESOLUTION_12B;
    s_hadc1.Init.ScanConvMode          = DISABLE;
    s_hadc1.Init.ContinuousConvMode    = DISABLE;
    s_hadc1.Init.DiscontinuousConvMode = DISABLE;
    s_hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    s_hadc1.Init.NbrOfConversion       = 1;
    if (HAL_ADC_Init(&s_hadc1) != HAL_OK)
        return false;

    ADC_ChannelConfTypeDef cfg = {0};
    cfg.Channel      = ADC_CHANNEL_14;   /* PC4 = ADC1_IN14 */
    cfg.Rank         = 1;
    cfg.SamplingTime = ADC_SAMPLETIME_480CYCLES;
    if (HAL_ADC_ConfigChannel(&s_hadc1, &cfg) != HAL_OK)
        return false;
#endif /* !OPEN_SENSOR_ADC_POWER && OPEN_SENSOR_ADC_MOTOR */

    s_hw_ready = true;
    return true;
}

bool motor_hw_ready(void)
{
    return s_hw_ready;
}

/* ── PWM 设置: duty -1..1 → CCR + 通道极性 ──
 * ponytail: 修正 DRV8870 单向反相 (无 PH/EN, IN1/IN2 均为相位输入)。
 * 接法 IN1=方向GPIO(固定电平), IN2=本通道PWM:
 *   正转 IN1=1: IN2 低占 duty 比例才正转 → 通道极性取反, CCR=|duty|*PERIOD
 *   反转 IN1=0: IN2 高占 |duty| 比例即反转 → 极性正常
 *   停   duty=0: IN1=0, 极性正常, CCR=0 → (0,0) 滑行
 * CCER CCxP 位 = 4*(ch-1)+1; ch = channel>>2 (CH3=2→bit9, CH4=3→bit13)
 * 天花板: 仅适配"方向脚固定+PWM脚"接法; 若改真双 PWM(方案A) 应删掉极性翻转。 */
void motor_pwm_set(uint32_t channel, float duty)
{
    if (!s_hw_ready)
        return;
    if (duty >  1.0f) duty =  1.0f;
    if (duty < -1.0f) duty = -1.0f;

    const uint32_t pol_bit = 1u << (((channel >> 2) * 4u) + 1u);
    if (duty > 0.0f)
        s_motor_htim4.Instance->CCER |= pol_bit;    /* 正转: 极性低(反相) */
    else
        s_motor_htim4.Instance->CCER &= ~pol_bit;   /* 反转/停: 极性正常 */

    __HAL_TIM_SET_COMPARE(&s_motor_htim4, channel,
                          (uint32_t)(fabsf(duty) * MOTOR_PWM_PERIOD));
}

/* ── ADC 读取 (PC4 / ADC1_IN14) ── */
void motor_adc_read(float *volt_v, bool *ok)
{
    *ok = false;
#if !OPEN_SENSOR_ADC_MOTOR
    /* 采样口未接: 直接返回无效, 避免读到悬空电平 */
    (void)volt_v;
    return;
#endif

    if (!s_hw_ready || volt_v == NULL)
        return;

    if (HAL_ADC_Start(&s_hadc1) != HAL_OK)
        return;
    if (HAL_ADC_PollForConversion(&s_hadc1, 10) != HAL_OK)
    {
        HAL_ADC_Stop(&s_hadc1);
        return;
    }
    const uint32_t raw = HAL_ADC_GetValue(&s_hadc1);
    HAL_ADC_Stop(&s_hadc1);

    *volt_v = (float)raw * 3.3f / 4095.0f;
    *ok = true;
}

/* ── motorA 专属 ── */
void motorA_init(void)
{
    motor_hw_init();
    /* 未接入时 hw_ok 必须为 false: 共享硬件 init 成功不代表 A 可用 */
    g_motor_status_a.hw_ok = s_hw_ready && (OPEN_MOTOR_A != 0);
}

void motorA_set(float duty)
{
#if !OPEN_MOTOR_A
    (void)duty;   /* 未接入: 不碰 PD12/PD14 */
    return;
#endif
    if (!s_hw_ready)
        return;

    if (duty >  1.0f) duty =  1.0f;
    if (duty < -1.0f) duty = -1.0f;

    /* 方向脚: 正=1, 反/零=0 */
    HAL_GPIO_WritePin(MOTOR_PWM_PORT, MOTOR_A_DIR_PIN,
                      (duty > 0.0f) ? GPIO_PIN_SET : GPIO_PIN_RESET);

    motor_pwm_set(TIM_CHANNEL_3, duty);
    g_motor_status_a.duty = duty;
}

void motorA_stop(void)
{
    motorA_set(0.0f);
}

/* ── FreeRTOS: 命令队列 + 独立任务 ── */
#define MOTOR_A_TASK_STACK   192   /* words */
#define MOTOR_A_TASK_PRIO    1
#define MOTOR_A_PERIOD_MS    10
#define MOTOR_A_QUEUE_LEN    4

static TaskHandle_t  s_task_a = NULL;
static QueueHandle_t s_queue_a = NULL;

static void motorA_task(void *arg)
{
    (void)arg;
    MotorCmd_t cmd;

    for (;;)
    {
        /* 生产: g_fp_out.motor_l 打包入队 (覆写旧帧, 保最新) */
        MotorCmd_t fresh = { .duty = g_fp_out.motor_l };
        (void)xQueueOverwrite(s_queue_a, &fresh);

        /* 消费: 取最新命令施加到硬件 */
        if (xQueuePeek(s_queue_a, &cmd, pdMS_TO_TICKS(MOTOR_A_PERIOD_MS)) == pdTRUE)
            motorA_set(cmd.duty);

        vTaskDelay(pdMS_TO_TICKS(MOTOR_A_PERIOD_MS));
    }
}

void motorA_start(void)
{
    motorA_init();
    if (!s_hw_ready || s_task_a != NULL)
        return;

    /* 堆分配: 队列 + 任务 TCB/栈来自 FreeRTOS 堆, 需确认 configTOTAL_HEAP_SIZE 余量 */
    if (s_queue_a == NULL)
    {
        s_queue_a = xQueueCreate(MOTOR_A_QUEUE_LEN, sizeof(MotorCmd_t));
        if (s_queue_a == NULL)
            return;
    }

    if (xTaskCreate(motorA_task, "motA", MOTOR_A_TASK_STACK, NULL,
                    MOTOR_A_TASK_PRIO, &s_task_a) != pdPASS)
        s_task_a = NULL;
}

void motorA_stop_task(void)
{
    if (s_task_a != NULL)
    {
        vTaskDelete(s_task_a);
        s_task_a = NULL;
    }
    motorA_stop();
}
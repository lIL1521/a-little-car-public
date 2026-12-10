/*
 * motorC — 前齿条转向机构 (OPEN_MOTOR_C=1 才参与编译)
 *
 * - 有刷直流 + 方向 GPIO + PWM, 与 motorA/B 同接法 (DRV8870 IN1=方向, IN2=PWM)
 * - 引脚/TIM 全部来自 open_calc.h, 未确认引脚时 OPEN_MOTOR_C=0 → 整个文件为空
 * - 不建 FreeRTOS 任务: 由 motorcontrol 10ms 任务直写 (省 192w 栈/队列)
 */
#include "open_calc.h"

#if OPEN_MOTOR_C

#include "motorC.h"
#include "stm32f4xx_hal.h"
#include <math.h>

static TIM_HandleTypeDef s_htim_c;
static bool s_hw_ready = false;

void motorC_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    if (s_hw_ready)
        return;

    OPEN_MOTOR_C_GPIO_CLK_EN();
    OPEN_MOTOR_C_TIM_CLK_EN();

    /* 方向脚: 推挽输出, 初始低 = 停止/反转侧 */
    gpio.Pin   = OPEN_MOTOR_C_DIR_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(OPEN_MOTOR_C_DIR_PORT, &gpio);
    HAL_GPIO_WritePin(OPEN_MOTOR_C_DIR_PORT, OPEN_MOTOR_C_DIR_PIN, GPIO_PIN_RESET);

    /* PWM 脚: 复用推挽 */
    gpio.Pin       = OPEN_MOTOR_C_PWM_PIN;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Alternate = OPEN_MOTOR_C_PWM_AF;
    HAL_GPIO_Init(OPEN_MOTOR_C_PWM_PORT, &gpio);

    /* PWM: 84MHz / PSC / PERIOD (默认 21kHz, 与 A/B 一致) */
    s_htim_c.Instance               = OPEN_MOTOR_C_PWM_TIM;
    s_htim_c.Init.Prescaler         = OPEN_MOTOR_C_PWM_PSC - 1;
    s_htim_c.Init.CounterMode       = TIM_COUNTERMODE_UP;
    s_htim_c.Init.Period            = OPEN_MOTOR_C_PWM_PERIOD - 1;
    s_htim_c.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    if (HAL_TIM_PWM_Init(&s_htim_c) != HAL_OK)
        return;

    TIM_OC_InitTypeDef oc = {0};
    oc.OCMode     = TIM_OCMODE_PWM1;
    oc.Pulse      = 0;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    if (HAL_TIM_PWM_ConfigChannel(&s_htim_c, &oc, OPEN_MOTOR_C_PWM_CHANNEL) != HAL_OK)
        return;
    if (HAL_TIM_PWM_Start(&s_htim_c, OPEN_MOTOR_C_PWM_CHANNEL) != HAL_OK)
        return;

#if OPEN_MOTOR_C_TIM_ADVANCED
    /* TIM1/TIM8 等高级定时器: CH 输出需主输出使能, 否则不出波形 */
    __HAL_TIM_MOE_ENABLE(&s_htim_c);
#endif

    s_hw_ready = true;
}

void motorC_set(float duty)
{
    if (!s_hw_ready)
        return;

    if (duty >  1.0f) duty =  1.0f;
    if (duty < -1.0f) duty = -1.0f;

    HAL_GPIO_WritePin(OPEN_MOTOR_C_DIR_PORT, OPEN_MOTOR_C_DIR_PIN,
                      (duty > 0.0f) ? GPIO_PIN_SET : GPIO_PIN_RESET);

    /* 与 motor_pwm_set 同一套反相逻辑: 正转通道极性取反, 反转/停正常 */
    const uint32_t pol_bit = 1u << (((OPEN_MOTOR_C_PWM_CHANNEL >> 2) * 4u) + 1u);
    if (duty > 0.0f)
        s_htim_c.Instance->CCER |= pol_bit;
    else
        s_htim_c.Instance->CCER &= ~pol_bit;

    __HAL_TIM_SET_COMPARE(&s_htim_c, OPEN_MOTOR_C_PWM_CHANNEL,
                          (uint32_t)(fabsf(duty) * OPEN_MOTOR_C_PWM_PERIOD));
}

void motorC_stop(void)
{
    motorC_set(0.0f);
}

#else /* !OPEN_MOTOR_C */

/* 未启用: 不产生代码 (引脚未确认前不允许上电驱动齿条) */
typedef int motorc_unused_t;

#endif /* OPEN_MOTOR_C */

#include "led_pwm.h"

// --- PWM 配置 ---
#define PWM_PERIOD_VALUE  1000  
static TIM_HandleTypeDef htim3; 

// --- DMA 自动呼吸配置 ---
#define BREATHE_TABLE_SIZE 100  
static uint16_t breathe_table[BREATHE_TABLE_SIZE]; 
static TIM_HandleTypeDef htim6; 
static DMA_HandleTypeDef hdma_tim6_up; 

static void BSP_LED_ErrorTrap(void)
{
    while (1) {
    }
}

void BSP_LED_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    // 1. 开启时钟
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();
    __HAL_RCC_TIM6_CLK_ENABLE(); 
    __HAL_RCC_DMA1_CLK_ENABLE();

    // 2. 配置 LED1 (PA7) 为普通推挽输出
    GPIO_InitStruct.Pin = LED1_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(LED1_PORT, &GPIO_InitStruct);
    HAL_GPIO_WritePin(LED1_PORT, LED1_PIN, GPIO_PIN_RESET);

    // 3. 配置 LED0 (PA6) 为 PWM 复用输出
    GPIO_InitStruct.Pin = LED0_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Alternate = GPIO_AF2_TIM3;
    HAL_GPIO_Init(LED0_PORT, &GPIO_InitStruct);

    // 4. 配置 TIM3 (PWM)
    htim3.Instance = TIM3;
    htim3.Init.Prescaler = 84 - 1;      
    htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim3.Init.Period = PWM_PERIOD_VALUE - 1; 
    if (HAL_TIM_PWM_Init(&htim3) != HAL_OK) {
        BSP_LED_ErrorTrap();
    }

    TIM_OC_InitTypeDef sConfigOC = {0};
    sConfigOC.OCMode = TIM_OCMODE_PWM1;
    sConfigOC.Pulse = 0;
    sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
    if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_1) != HAL_OK) {
        BSP_LED_ErrorTrap();
    }
    if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_1) != HAL_OK) {
        BSP_LED_ErrorTrap();
    }

    // 5. 生成呼吸表 (简单的三角波)
    for (int i = 0; i < BREATHE_TABLE_SIZE; i++) {
        if (i < BREATHE_TABLE_SIZE / 2) {
            breathe_table[i] = (i * PWM_PERIOD_VALUE) / (BREATHE_TABLE_SIZE / 2);
        } else {
            breathe_table[i] = PWM_PERIOD_VALUE - ((i - BREATHE_TABLE_SIZE / 2) * PWM_PERIOD_VALUE) / (BREATHE_TABLE_SIZE / 2);
        }
    }

    // 6. 配置 TIM6 (控制呼吸速度)
    htim6.Instance = TIM6;
    htim6.Init.Prescaler = 8400 - 1;    // 10KHz
    htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim6.Init.Period = 200 - 1;        // 20ms
    if (HAL_TIM_Base_Init(&htim6) != HAL_OK) {
        BSP_LED_ErrorTrap();
    }

    // 7. 配置 DMA
    // STM32F407: TIM6_UP 对应 DMA1 Stream1 Channel7
    hdma_tim6_up.Instance = DMA1_Stream1; 
    hdma_tim6_up.Init.Channel = DMA_CHANNEL_7; 
    hdma_tim6_up.Init.Direction = DMA_MEMORY_TO_PERIPH; 
    hdma_tim6_up.Init.PeriphInc = DMA_PINC_DISABLE;     
    hdma_tim6_up.Init.MemInc = DMA_MINC_ENABLE;         
    hdma_tim6_up.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD; 
    hdma_tim6_up.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;    
    hdma_tim6_up.Init.Mode = DMA_CIRCULAR;              
    hdma_tim6_up.Init.Priority = DMA_PRIORITY_LOW;
    hdma_tim6_up.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    
    if (HAL_DMA_Init(&hdma_tim6_up) != HAL_OK) {
        BSP_LED_ErrorTrap();
    }
    __HAL_LINKDMA(&htim6, hdma[TIM_DMA_ID_UPDATE], hdma_tim6_up);

    // 8. 启动 DMA 传输
    if (HAL_DMA_Start(&hdma_tim6_up, (uint32_t)breathe_table, (uint32_t)&(TIM3->CCR1), BREATHE_TABLE_SIZE) != HAL_OK) {
        BSP_LED_ErrorTrap();
    }

    // 9. 开启 TIM6 的 DMA 请求并启动定时器
    __HAL_TIM_ENABLE_DMA(&htim6, TIM_DMA_UPDATE);
    if (HAL_TIM_Base_Start(&htim6) != HAL_OK) {
        BSP_LED_ErrorTrap();
    }
}

void BSP_LED_SetState(LED_ID_t id, uint8_t state)
{
    if (id == LED_ID_0)
    {
        // 手动控制时，先停止 DMA
        HAL_TIM_Base_Stop(&htim6); 
        HAL_DMA_Abort(&hdma_tim6_up);
        
        if (state != 0) {
            __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, PWM_PERIOD_VALUE - 1);
        } else {
            __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, 0);
        }
    }
    else if (id == LED_ID_1)
    {
        GPIO_PinState pinState = (state != 0) ? GPIO_PIN_SET : GPIO_PIN_RESET;
        HAL_GPIO_WritePin(LED1_PORT, LED1_PIN, pinState);
    }
}
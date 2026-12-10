#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx_hal.h"

#define PORTNVIC_INT_CTRL_REG     ( *( ( volatile uint32_t * ) 0xe000ed04 ) )
#define PORTNVIC_PENDSVSET_BIT    ( 1UL << 28UL )

void vPortSetupTimerInterrupt(void)
{
}

void osSystickHandler(void)
{
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        portDISABLE_INTERRUPTS();
        if (xTaskIncrementTick() != pdFALSE)
        {
            PORTNVIC_INT_CTRL_REG = PORTNVIC_PENDSVSET_BIT;
        }
        portENABLE_INTERRUPTS();
    }
}

static StackType_t s_idle_task_stack[configMINIMAL_STACK_SIZE];
static StaticTask_t s_idle_task_tcb;

void vApplicationGetIdleTaskMemory(StaticTask_t **ppxIdleTaskTCBBuffer,
                                   StackType_t **ppxIdleTaskStackBuffer,
                                   uint32_t *pulIdleTaskStackSize)
{
    *ppxIdleTaskTCBBuffer = &s_idle_task_tcb;
    *ppxIdleTaskStackBuffer = s_idle_task_stack;
    *pulIdleTaskStackSize = configMINIMAL_STACK_SIZE;
}

#if (configUSE_TIMERS == 1)
static StackType_t s_timer_task_stack[configTIMER_TASK_STACK_DEPTH];
static StaticTask_t s_timer_task_tcb;

void vApplicationGetTimerTaskMemory(StaticTask_t **ppxTimerTaskTCBBuffer,
                                    StackType_t **ppxTimerTaskStackBuffer,
                                    uint32_t *pulTimerTaskStackSize)
{
    *ppxTimerTaskTCBBuffer = &s_timer_task_tcb;
    *ppxTimerTaskStackBuffer = s_timer_task_stack;
    *pulTimerTaskStackSize = configTIMER_TASK_STACK_DEPTH;
}
#endif

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "stm32f4xx_hal.h"

/*=========================================================
=            基础调度配置                                =
=========================================================*/

#define configUSE_PREEMPTION                    1  // 启用抢占式调度
#define configUSE_TIME_SLICING                  1  // 启用时间片轮转
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1  // 启用端口优化的任务选择
#define configUSE_TICKLESS_IDLE                 0  // 禁用无滴答空闲模式

#define configCPU_CLOCK_HZ                      (SystemCoreClock) // CPU 时钟频率
#define configTICK_RATE_HZ                      ((TickType_t)1000) // 每秒 1000 个滴答，即 1ms 的滴答周期

#define configMAX_PRIORITIES                    10 // 任务优先级数量，实际使用时根据需要调整
#define configMINIMAL_STACK_SIZE                ((uint16_t)170) // 最小堆栈大小（单位: words），170 words ≈ 680B 空闲任务够用
#define configTOTAL_HEAP_SIZE                   ((size_t)(24 * 1024)) // 总堆内存大小，24KB 足以支撑现有动态分配
#define configMAX_TASK_NAME_LEN                 16 // 任务名称最大长度，单位为字符，根据需要调整

#define configUSE_16_BIT_TICKS                  0 // 使用 32 位滴答计数器，适用于 STM32F4 的 32 位架构
#define configIDLE_SHOULD_YIELD                 1 // 允许空闲任务让出 CPU 给同优先级的其他任务
#define configUSE_IDLE_HOOK                     0 // 禁用空闲钩子函数
#define configUSE_TICK_HOOK                     0 // 禁用滴答钩子函数

/*=========================================================
=            同步机制                                     =
=========================================================*/

#define configUSE_MUTEXES                       1 // 启用互斥锁
#define configUSE_RECURSIVE_MUTEXES             1 // 启用递归互斥锁
#define configUSE_COUNTING_SEMAPHORES           1 	// 启用计数信号量
#define configUSE_QUEUE_SETS                    1 // 启用队列集合
#define configUSE_TASK_NOTIFICATIONS            1 // 启用任务通知
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   3 	// 每个任务的通知数组长度，根据需要调整

/*=========================================================
=            软件定时器 (全工程无 xTimerCreate → 关闭)    =
=========================================================*/

#define configUSE_TIMERS                        0 // 关闭: 无软件定时器使用, 省下 2KB 守护任务栈 + 20 槽命令队列
#define configTIMER_TASK_PRIORITY               3 // 定时器任务优先级，根据实际需求调整
#define configTIMER_QUEUE_LENGTH                20 // 定时器命令队列长度，根据实际定时器使用情况调整
#define configTIMER_TASK_STACK_DEPTH            512 // 定时器任务堆栈深度（单位: words）
/*=========================================================
=            内存管理                                     =
=========================================================*/

#define configUSE_MALLOC_FAILED_HOOK            0 // 禁用内存分配失败钩子函数（项目初期不需要）
#define configCHECK_FOR_STACK_OVERFLOW          0 // 禁用堆栈溢出检查（项目初期不需要）
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        1 // 启用动态内存分配

/*=========================================================
=            运行时统计（调试用）                         =
=========================================================*/

#define configGENERATE_RUN_TIME_STATS           0
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    1

/*=========================================================
=            中断优先级（STM32F4 专用）                  =
=========================================================*/

#ifdef __NVIC_PRIO_BITS
 #define configPRIO_BITS       __NVIC_PRIO_BITS
#else
 #define configPRIO_BITS       4
#endif

#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5

#define configKERNEL_INTERRUPT_PRIORITY \
	( configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )

#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
	( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )

/*=========================================================
=            API 使能                                     =
=========================================================*/

#define INCLUDE_vTaskPrioritySet            1 // 使能 vTaskPrioritySet API
#define INCLUDE_uxTaskPriorityGet           1 // 使能 uxTaskPriorityGet API
#define INCLUDE_vTaskDelete                 1 // 使能 vTaskDelete API
#define INCLUDE_vTaskSuspend                1 	// 使能 vTaskSuspend API
#define INCLUDE_vTaskDelayUntil             1 // 使能 vTaskDelayUntil API
#define INCLUDE_vTaskDelay                  1 // 使能 vTaskDelay API
#define INCLUDE_xTaskGetSchedulerState      1 // 使能 xTaskGetSchedulerState API
#define INCLUDE_xTaskGetCurrentTaskHandle   1 // 使能 xTaskGetCurrentTaskHandle API
#define INCLUDE_xTimerPendFunctionCall      0 // 依赖软件定时器 (configUSE_TIMERS=1 时才可开, 否则 timers.c 编译期 #error)

/*=========================================================
=            中断映射                                     =
=========================================================*/

#define vPortSVCHandler    SVC_Handler // 将 FreeRTOS 的 SVCHandler 映射到 CMSIS 定义的 SVC_Handler
#define xPortPendSVHandler PendSV_Handler // 将 FreeRTOS 的 PendSVHandler 映射到 CMSIS 定义的 PendSV_Handler

#endif
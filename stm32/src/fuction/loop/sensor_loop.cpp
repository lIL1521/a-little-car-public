/*
 * 传感器主循环入口 (临时验证用)
 * - setup() 已启动 FreeRTOS 调度器, Arduino loop() 不会执行 → 用静态任务
 * - 2ms 轮询: 霍尔边沿消费及时 (PC4 电流检测已关闭)
 * - 各模块内部按 1s 输出临时日志, 可用 POWER_ADC_LOG_EN / HALL_SENSOR_LOG_EN 关闭
 */
#include "sensor_loop.h"

#include "FreeRTOS.h"
#include "task.h"

#include "sensors/hall_sensor.h"
#include "sensors/power_adc.h"

#define SENSOR_LOOP_STACK      512u   /* words (2KB): Log.printf 内部 512B 缓冲 */
#define SENSOR_LOOP_PRIO       1u
#define SENSOR_LOOP_PERIOD_MS  2u     /* 霍尔边沿消费上限约 500Hz */

static StackType_t  s_sensor_loop_stack[SENSOR_LOOP_STACK];
static StaticTask_t s_sensor_loop_tcb;

static void sensor_loop_task(void *arg)
{
    (void)arg;

    power_adc_init();
    hall_sensor_init();

    for (;;)
    {
        power_adc_poll();
        hall_sensor_poll();
        vTaskDelay(pdMS_TO_TICKS(SENSOR_LOOP_PERIOD_MS));
    }
}

void sensor_loop_start(void)
{
    xTaskCreateStatic(sensor_loop_task, "sensor", SENSOR_LOOP_STACK,
                      NULL, SENSOR_LOOP_PRIO,
                      s_sensor_loop_stack, &s_sensor_loop_tcb);
}

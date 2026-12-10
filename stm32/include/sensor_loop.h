#ifndef SENSOR_LOOP_H
#define SENSOR_LOOP_H

#ifdef __cplusplus
extern "C" {
#endif

/* 临时传感器入口: 创建静态 FreeRTOS 任务 (5ms 轮询)
 * 说明: setup() 已调用 vTaskStartScheduler(), Arduino loop() 不会执行,
 *       因此入口做成低优先级任务; 须在 vTaskStartScheduler() 之前调用 */
void sensor_loop_start(void);

#ifdef __cplusplus
}
#endif

#endif /* SENSOR_LOOP_H */

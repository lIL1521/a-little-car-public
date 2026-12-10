/**
 * @file    usb_msc_task.cpp
 * @brief   USB MSC 挂载任务（C++ 侧：日志 / FreeRTOS / 会话监控）
 */

#include <Arduino.h>
#include "usb_msc.h"
#include "sd_lock.h"
#include "sd_bus.h"
#include "spi.h"
#include "swo.h"

#include "FreeRTOS.h"
#include "task.h"

#define USB_MSC_STACK 512

/* 日志采样周期（ms）。提高频率前先完成 MSC 异步 worker，
 * 否则 2KB 会话缓冲会在几十秒内写满。 */
#define SD_LOG_PERIOD_MS 1000u

static_assert(sizeof(sd_log_rec_t) == 62, "sd_log_rec_t layout changed");

static StackType_t s_usb_msc_stack[USB_MSC_STACK];
static StaticTask_t s_usb_msc_tcb;

static void vUsbMscTask(void *pvParameters)
{
	(void)pvParameters;

	/* 先让出一个节拍：等 setup 期间创建的任务就绪，也让本任务的查卡
	 * 忙等（HAL_SD_Init 轮询）落在低优先级上，期间高优先级任务可抢占。 */
	vTaskDelay(1);

	/* 开机一次性查卡 + 脏卡恢复。 */
	sd_lock_boot();
	if (!sd_lock_media_ok()) {
		Log.println("[usb] no usable SD at boot -> USB-MSC not started");
		for (;;) {
			vTaskDelay(pdMS_TO_TICKS(1000));
		}
	}

	if (usb_msc_hw_start() != 0) {
		Log.println("[usb] MSC device start failed");
		for (;;) {
			vTaskDelay(pdMS_TO_TICKS(1000));
		}
	}
	Log.println("[usb] Type-C MSC online: SD mapped as read-only removable disk");

	/* 周期驱动会话状态机（begin/end、掉卡报警）+ 定长二进制记录落卡。 */
	TickType_t last_log = xTaskGetTickCount();
	for (;;) {
		sd_lock_monitor();
		TickType_t now = xTaskGetTickCount();
		if ((now - last_log) >= pdMS_TO_TICKS(SD_LOG_PERIOD_MS)) {
			last_log = now;

			/* 一条记录直接就是一个定长结构：不用格式化、不用 snprintf，
			 * 62 B 固定长度，PC 端按结构解析即可。 */
			sd_log_rec_t rec;
			const SpiSensorData_t *s = &g_spi_sensor;
			rec.t_ms = (uint32_t)now;
			for (int i = 0; i < 3; i++) {
				rec.accel[i] = s->accel[i];
				rec.gyro[i]  = s->gyro[i];
			}
			for (int i = 0; i < 4; i++) {
				rec.quat[i] = s->orientation[i];
			}
			rec.lat = (int32_t)(s->latitude * 1e7);
			rec.lon = (int32_t)(s->longitude * 1e7);
			rec.alt = (int32_t)(s->altitude * 100.0);
			rec.marker_imu = s->marker_imu;
			rec.marker_gps = s->marker_gps;
			rec.gps_status = s->gps_status;

			(void)sd_lock_write((const uint8_t *)&rec, sizeof(rec));
		}
		vTaskDelay(pdMS_TO_TICKS(200));
	}
}

void usb_msc_start_task(void)
{
	/* 信号量须在调度器启动前创建。 */
	sd_lock_init();
	sd_bus_init();

	(void)xTaskCreateStatic(vUsbMscTask, "usb_msc", USB_MSC_STACK, NULL, 0,
	                        s_usb_msc_stack, &s_usb_msc_tcb);
}

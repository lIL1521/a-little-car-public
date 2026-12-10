#include "sd_bus.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "semphr.h"

static SemaphoreHandle_t s_bus = NULL;

static int sd_bus_in_isr(void)
{
	return (__get_IPSR() & 0xFFu) != 0u;
}

void sd_bus_init(void)
{
	if (s_bus == NULL) {
		s_bus = xSemaphoreCreateBinary();
		if (s_bus != NULL) {
			(void)xSemaphoreGive(s_bus);
		}
	}
}

int sd_bus_take(uint32_t timeout_ms)
{
	if (s_bus == NULL) {
		return 0;
	}
	if (sd_bus_in_isr()) {
		BaseType_t woken = pdFALSE;
		BaseType_t ok = xSemaphoreTakeFromISR(s_bus, &woken);
		portYIELD_FROM_ISR(woken);
		return (ok == pdTRUE) ? 1 : 0;
	}
	return (xSemaphoreTake(s_bus, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) ? 1 : 0;
}

void sd_bus_give(void)
{
	if (s_bus == NULL) {
		return;
	}
	if (sd_bus_in_isr()) {
		BaseType_t woken = pdFALSE;
		(void)xSemaphoreGiveFromISR(s_bus, &woken);
		portYIELD_FROM_ISR(woken);
	} else {
		(void)xSemaphoreGive(s_bus);
	}
}

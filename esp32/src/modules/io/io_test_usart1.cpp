#include "io.h"

static TaskHandle_t s_uart2_raw_monitor_task = NULL;
static bool s_uart2_raw_monitor_started = false;

static void io_test_uart2_raw_monitor_task(void *pvParameters)
{
	(void)pvParameters;

	uint8_t rx_buf[128];

	printf("[UART2 RAW] monitor started, TX=%d RX=%d\n",
		   (int)TX_DATA_PIN_STM32,
		   (int)RX_DATA_PIN_STM32);

	for (;;) {
		int len = uart_read_bytes(UART_NUM_STM32,
								  rx_buf,
								  sizeof(rx_buf),
								  pdMS_TO_TICKS(200));
		if (len > 0) {
			printf("[UART2 RAW] rx %d bytes | HEX:", len);
			for (int i = 0; i < len; ++i) {
				printf(" %02X", (unsigned int)rx_buf[i]);
			}

			printf(" | ASCII: ");
			for (int i = 0; i < len; ++i) {
				char c = (char)rx_buf[i];
				if (c >= 32 && c <= 126) {
					printf("%c", c);
				} else {
					printf(".");
				}
			}
			printf("\n");
		}
	}
}

void io_test_usart1_start_raw_monitor(void)
{
	if (s_uart2_raw_monitor_started) {
		return;
	}

	uart_config_t uart_config = {
		.baud_rate = 115200,
		.data_bits = UART_DATA_8_BITS,
		.parity = UART_PARITY_DISABLE,
		.stop_bits = UART_STOP_BITS_1,
		.flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
		.source_clk = UART_SCLK_APB,
	};

	if (!uart_is_driver_installed(UART_NUM_STM32)) {
		uart_driver_install(UART_NUM_STM32, 2048, 0, 0, NULL, 0);
	}

	uart_param_config(UART_NUM_STM32, &uart_config);
	uart_set_pin(UART_NUM_STM32,
				 TX_DATA_PIN_STM32,
				 RX_DATA_PIN_STM32,
				 UART_PIN_NO_CHANGE,
				 UART_PIN_NO_CHANGE);

	BaseType_t ok = xTaskCreatePinnedToCore(
		io_test_uart2_raw_monitor_task,
		"uart2_raw_mon",
		4096,
		NULL,
		tskIDLE_PRIORITY + 1,
		&s_uart2_raw_monitor_task,
		1);

	if (ok == pdPASS) {
		s_uart2_raw_monitor_started = true;
	} else {
		printf("[UART2 RAW] failed to create task\n");
	}
}

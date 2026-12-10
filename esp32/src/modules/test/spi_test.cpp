#include "hspi.h"

#if HSPI_TEST_ENABLE

#include "hspi.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "SPI_TEST";
static TaskHandle_t s_spi_test_task = NULL;

static void spi_test_task(void *arg)
{
    ESP_LOGI(TAG, "SPI test started, sending random data every 1s");

    // 请求 SPI 链路恢复（若此前因超时进入 DOWN 状态）
    hspi_slave_request_recovery();

    // 等待链路恢复（最长等 3s，每 200ms 检查一次）
    for (int i = 0; i < 15; i++) {
        if (hspi_slave_is_link_active()) {
            ESP_LOGI(TAG, "SPI link is active");
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }

    uint8_t tx_buf[64];
    uint8_t rx_buf[64];
    uint32_t seq = 0;

    while (1) {
        // 读取上一次传输中 STM32 发来的数据
        size_t rx_len = hspi_slave_recv(rx_buf, sizeof(rx_buf), 0);
        if (rx_len > 0) {
            ESP_LOGI(TAG, "RX seq=%lu len=%u", (unsigned long)seq, (unsigned)rx_len);
            ESP_LOG_BUFFER_HEX_LEVEL(TAG, rx_buf, rx_len, ESP_LOG_INFO);
        }

        // 填充序号(4B) + 随机数据
        size_t len = (esp_random() % 28) + 5;  // 5~32 字节，至少含序号
        tx_buf[0] = (seq >> 24) & 0xFF;
        tx_buf[1] = (seq >> 16) & 0xFF;
        tx_buf[2] = (seq >> 8) & 0xFF;
        tx_buf[3] = seq & 0xFF;
        for (size_t i = 4; i < len; i++) {
            tx_buf[i] = (uint8_t)(esp_random() & 0xFF);
        }

        esp_err_t ret = hspi_slave_send(tx_buf, len);
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "TX seq=%lu len=%u", (unsigned long)seq, (unsigned)len);
        } else {
            ESP_LOGW(TAG, "TX failed: %s, seq=%lu", esp_err_to_name(ret), (unsigned long)seq);
        }

        seq++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void spi_test_start(void)
{
    if (s_spi_test_task != NULL) {
        ESP_LOGW(TAG, "SPI test already running");
        return;
    }
    xTaskCreate(spi_test_task, "spi_test", 3072, NULL, 3, &s_spi_test_task);
}

void spi_test_stop(void)
{
    if (s_spi_test_task != NULL) {
        vTaskDelete(s_spi_test_task);
        s_spi_test_task = NULL;
        ESP_LOGI(TAG, "SPI test stopped");
    }
}

#endif // HSPI_TEST_ENABLE

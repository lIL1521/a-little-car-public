#include "spi.h"
#include "swo.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <Arduino.h>
#include "FreeRTOS.h"
#include "task.h"

static TaskHandle_t s_spi_test_task = NULL;

/* 回环测试参数 */
#define LOOPBACK_LEN  32
#define LOG_INTERVAL  50      /* 每 N 次打印一次统计 */

static struct {
    uint8_t  tx_buf[LOOPBACK_LEN];  /* 上次发送的 pattern */
    uint32_t total;                  /* 总传输次数 */
    uint32_t passed;                 /* 数据匹配次数 */
    uint32_t failed;                 /* 数据不匹配/失败次数 */
    volatile bool busy;              /* 等待回环结果中 */
} s_lb;

/* 最近一次不匹配详情（回调写入，统计打印读取） */
static struct {
    uint8_t  tx[LOOPBACK_LEN];
    uint8_t  rx[LOOPBACK_LEN];
    uint16_t len;
    uint16_t first_diff;
    bool     valid;
} s_last_mismatch;

/* 生成随机测试数据 */
static void spi_test_gen_pattern(uint8_t *buf, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++)
        buf[i] = (uint8_t)rand();
}

/* SPI 回环回调：校验接收数据是否等于发送数据 */
static void spi_test_loopback_cb(SpiStatus_t status, const uint8_t *rx_data, uint16_t len)
{
    if (status != SPI_STATUS_OK || rx_data == NULL || len == 0) {
        s_lb.failed++;
        s_lb.busy = false;
        return;
    }

    bool match = (len == LOOPBACK_LEN) &&
                 (memcmp(rx_data, s_lb.tx_buf, len) == 0);

    if (match) {
        s_lb.passed++;
    } else {
        s_lb.failed++;
        /* 保存最近一次不匹配详情 */
        s_last_mismatch.len = len;
        memcpy(s_last_mismatch.tx, s_lb.tx_buf, len);
        memcpy(s_last_mismatch.rx, rx_data, len);
        s_last_mismatch.first_diff = 0xFFFF;
        for (uint16_t i = 0; i < len; i++) {
            if (s_lb.tx_buf[i] != rx_data[i]) {
                s_last_mismatch.first_diff = i;
                break;
            }
        }
        s_last_mismatch.valid = true;
    }
    s_lb.total++;
    s_lb.busy = false;
}

static void spi_test_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(3000));  /* 等待 SPI 链路就绪 */
    srand(HAL_GetTick());             /* 随机种子 */
    Log.printf("[SPI TEST] Loopback start, len=%u\n", LOOPBACK_LEN);

    while (1) {
        if (s_lb.busy) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        /* 生成随机测试数据 */
        spi_test_gen_pattern(s_lb.tx_buf, LOOPBACK_LEN);

        /* ponytail: 首包打印原始数据，供肉眼确认随机性 */
        if (s_lb.total == 0) {
            Log.printf("[SPI TEST] TX raw data:");
            for (uint16_t i = 0; i < LOOPBACK_LEN; i++)
                Log.printf(" %02X", s_lb.tx_buf[i]);
            Log.println();
        }

        s_lb.busy = true;
        SpiStatus_t ret = SPI_SendData(s_lb.tx_buf, LOOPBACK_LEN,
                                       spi_test_loopback_cb);
        if (ret != SPI_STATUS_OK) {
            s_lb.failed++;
            s_lb.total++;
            s_lb.busy = false;
        }

        /* 周期性打印统计（STM32 Arduino 默认不支持 %%f，用整数替代） */
        if (s_lb.total > 0 && s_lb.total % LOG_INTERVAL == 0) {
            uint32_t rate = (s_lb.total > 0)
                ? (s_lb.passed * 1000UL) / s_lb.total
                : 0;
            Log.printf("[SPI TEST] total=%lu pass=%lu fail=%lu (%lu.%lu%%)\n",
                   (unsigned long)s_lb.total,
                   (unsigned long)s_lb.passed,
                   (unsigned long)s_lb.failed,
                   (unsigned long)(rate / 10), (unsigned long)(rate % 10));

            /* 打印最近一次不匹配的详情（32字节 + 首个差异偏移） */
            if (s_last_mismatch.valid) {
                Log.printf("[SPI TEST] Last mismatch (len=%u):\n  TX:",
                              s_last_mismatch.len);
                for (uint16_t i = 0; i < s_last_mismatch.len; i++) {
                    if (i > 0 && i % 16 == 0) Log.printf("\n     ");
                    Log.printf(" %02X", s_last_mismatch.tx[i]);
                }
                Log.printf("\n  RX:");
                for (uint16_t i = 0; i < s_last_mismatch.len; i++) {
                    if (i > 0 && i % 16 == 0) Log.printf("\n     ");
                    if (i == s_last_mismatch.first_diff)
                        Log.printf(" [%02X]", s_last_mismatch.rx[i]);
                    else
                        Log.printf(" %02X", s_last_mismatch.rx[i]);
                }
                Log.printf("\n[SPI TEST] First diff at byte[%u]: TX=%02X RX=%02X\n",
                              s_last_mismatch.first_diff,
                              s_last_mismatch.tx[s_last_mismatch.first_diff],
                              s_last_mismatch.rx[s_last_mismatch.first_diff]);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void spi_test_start(void)
{
    if (s_spi_test_task != NULL) {
        Log.printf("[SPI TEST] Already running\n");
        return;
    }
    xTaskCreate(spi_test_task, "spi_test", 512, NULL, 1, &s_spi_test_task);
}

void spi_test_stop(void)
{
    if (s_spi_test_task != NULL) {
        vTaskDelete(s_spi_test_task);
        s_spi_test_task = NULL;
        s_lb.busy = false;
        Log.printf("[SPI TEST] Stopped\n");
    }
}
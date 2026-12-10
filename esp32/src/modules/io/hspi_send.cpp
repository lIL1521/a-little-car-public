#include "hspi_send.h"
#include "hspi.h"
#include <string.h>
#include <esp_log.h>
#include <esp_timer.h>

static const char *TAG = "HSPI_SEND";

// ── 60Hz 速率限制 ────────────────────────────────────────────
#define HSPI_SEND_MAX_HZ     60
#define HSPI_SEND_MIN_INTERVAL_US  (1000000ULL / HSPI_SEND_MAX_HZ)  // ~16667µs

// ── "SR" 属性标签 ────────────────────────────────────────────
#define ATTR_TAG_SIZE  2
static const uint8_t s_attr_tag[ATTR_TAG_SIZE] = { 'S', 'R' };

// ── 内部状态 ──────────────────────────────────────────────────
static int64_t s_last_send_us = 0;

esp_err_t hspi_send_raw(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0) {
#if SENSOR_SHARE_DEBUG
        printf("[DBG] HSPI_SEND: skipped (NULL or len=0)\n");
#endif
        return ESP_ERR_INVALID_ARG;
    }

#if SENSOR_SHARE_DEBUG
    printf("[DBG] HSPI_SEND: entry len=%u, s_last_send_us=%lld\n",
           (unsigned)len, (long long)s_last_send_us);
#endif

    // ── 60Hz 速率限制 ──
    int64_t now = esp_timer_get_time();
    if (now - s_last_send_us < (int64_t)HSPI_SEND_MIN_INTERVAL_US) {
        ESP_LOGI(TAG, "Rate limited, dropped (last=%lldµs ago)", (long long)(now - s_last_send_us));
#if SENSOR_SHARE_DEBUG
        printf("[DBG] HSPI_SEND: RATE LIMITED, dropped\n");
#endif
        return ESP_ERR_INVALID_STATE;  // 静默丢弃
    }

    // ── 构造 "SR" + raw_data ──
    size_t buf_len = ATTR_TAG_SIZE + len;
    if (buf_len > HSPI_MAX_TRANS_LEN) {
        ESP_LOGW(TAG, "Data too large: %u > %u", (unsigned)buf_len, HSPI_MAX_TRANS_LEN);
#if SENSOR_SHARE_DEBUG
        printf("[DBG] HSPI_SEND: data too large %u > %u\n", (unsigned)buf_len, HSPI_MAX_TRANS_LEN);
#endif
        return ESP_ERR_INVALID_SIZE;
    }

    uint8_t *buf = (uint8_t *)malloc(buf_len);
    if (buf == NULL) {
        ESP_LOGE(TAG, "OOM: %u bytes", (unsigned)buf_len);
#if SENSOR_SHARE_DEBUG
        printf("[DBG] HSPI_SEND: OOM %u bytes\n", (unsigned)buf_len);
#endif
        return ESP_ERR_NO_MEM;
    }

    memcpy(buf, s_attr_tag, ATTR_TAG_SIZE);
    memcpy(buf + ATTR_TAG_SIZE, data, len);

#if SENSOR_SHARE_DEBUG
    printf("[DBG] HSPI_SEND: calling hspi_slave_send(buf_len=%u)\n", (unsigned)buf_len);
#endif

    // ── 通过 HSPI 发送 ──
    esp_err_t ret = hspi_slave_send(buf, buf_len);
    free(buf);

#if SENSOR_SHARE_DEBUG
    printf("[DBG] HSPI_SEND: hspi_slave_send returned %s (0x%x)\n",
           esp_err_to_name(ret), ret);
#endif

    if (ret == ESP_OK) {
        s_last_send_us = now;
        ESP_LOGI(TAG, "Sent %u bytes (attr=SR) via SPI", (unsigned)buf_len);
    } else {
        ESP_LOGW(TAG, "hspi_slave_send failed: %s", esp_err_to_name(ret));
    }

    return ret;
}

bool hspi_send_is_ready(void)
{
    return hspi_slave_is_link_active();
}

#include "iphone_sensor.h"
#include "hspi_send.h"
#include "connect.h"       /* mqtt_sensor_feed：MQTT 上报 */
#include <esp_log.h>
#include <string.h>
/**
 * @brief iPhone 传感器数据格式
 * @details
 * data format:
 * offset  size  field
 *    0       8     imu_timestamp_ns   (uint64)
 *    8       4     accel.x            (float32)
 *    12      4     accel.y            (float32)
 *    16      4     accel.z            (float32)
 *    20      4     gyro.x             (float32)
 *    24      4     gyro.y             (float32)
 *    28      4     gyro.z             (float32)
 *    32      4     orientation.x      (float32)
 *    36      4     orientation.y      (float32)
 *    40      4     orientation.z      (float32)
 *    44      4     orientation.w      (float32)
 *    48      8     gps_timestamp_ns   (uint64)
 *    56      8     latitude           (float64)
 *    64      8     longitude          (float64)
 *    72      8     altitude           (float64)
 *    80      4     gps_status         (int32)
 *    total:  84 bytes
 */


static const char *TAG = "SensorShare";

// ── SensorStreamPacket_t (84B) 剥离 IMU/GPS 时钟后的布局 ─────────
#define PKT_TOTAL_LEN   84    // 完整包长
#define PKT_STRIP_LEN   70    // 剥离后: 标记 + 40 + 标记 + 28
// imu_timestamp_ns @0(8B)  → 每帧递增的 1 字节标记
// accel(12)+gyro(12)+quat(16) @8..47 → 紧随其后
// gps_timestamp_ns @48(8B)  → 每帧递增的 1 字节标记
// lat+lon+alt+status @56..83 → 紧随其后

//  发送到 SPI (STM32) 的数据格式 (剥离时钟后, 70 字节, little-endian)
//  offset  size  field
//     0       1     marker_imu             (每帧递增, 原 imu_timestamp_ns)
//     1      12     accel[3]               (float32 x,y,z)
//    13      12     gyro[3]                (float32 x,y,z)
//    25      16     orientation[4]         (float32 x,y,z,w)
//    41       1     marker_gps             (每帧递增, 原 gps_timestamp_ns)
//    42       8     latitude               (float64)
//    50       8     longitude              (float64)
//    58       8     altitude               (float64)
//    66       4     gps_status             (int32)
//    total:  70 bytes

/* 帧标记: STM32 端 mc_imu_poll() 以"值变化"判新帧, 恒 0 会被判永久失效 */
static uint8_t s_marker_imu = 0;
static uint8_t s_marker_gps = 0;

void iphone_sensor_share_feed(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0) {
#if SENSOR_SHARE_DEBUG
        printf("[DBG] SensorShare: skipped (NULL or len=0)\n");
#endif
        return;
    }

    // 84 字节完整包：剥离两个时间戳，各替换为一个每帧递增的标记，合并后发给 STM32
    uint8_t stripped[PKT_STRIP_LEN];
    const uint8_t *send_ptr = data;
    size_t send_len = len;

    if (len == PKT_TOTAL_LEN) {
        stripped[0]  = ++s_marker_imu;               // imu_timestamp_ns → 每帧递增标记
        memcpy(&stripped[1],  &data[8], 40);         // accel+gyro+quat (8..47)
        stripped[41] = ++s_marker_gps;               // gps_timestamp_ns → 每帧递增标记
        memcpy(&stripped[42], &data[56], 28);        // lat+lon+alt+status (56..83)
        send_ptr = stripped;
        send_len = PKT_STRIP_LEN;

        /* MQTT 上报原始 84B 包：core1 任务解析 + JSON 发布（含 STM32 在线状态） */
        mqtt_sensor_feed(data, len);
    }
    // 非 84 字节 → 原样透传（无法识别格式）

#if SENSOR_SHARE_DEBUG
    printf("[DBG] SensorShare: calling hspi_send_raw(len=%u)\n", (unsigned)send_len);
#endif

    esp_err_t ret = hspi_send_raw(send_ptr, send_len);

#if SENSOR_SHARE_DEBUG
    printf("[DBG] SensorShare: hspi_send_raw returned %s (0x%x)\n",
           esp_err_to_name(ret), ret);
#endif

    if (ret == ESP_OK) {
        #if SENSOR_SHARE_DEBUG
        ESP_LOGD(TAG, "Forwarded %u bytes to SPI", (unsigned)send_len);
        #endif
    }
    // 非 OK（限速/链路断开）静默丢弃 — 由 hspi_send_raw 负责日志
}

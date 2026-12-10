#include "./connect.h"
#include "./system.h"
#include "./io.h"
#include "iphone_sensor.h"

/* pair_mode.cpp 中定义的异步 HTTP 发送函数 */
void pair_send_to_server_async(const char *payload);

/* give_ip.cpp 中定义的 mDNS 目录访问重启函数 */
extern void mdns_access_restart();

void processReceivedData1(const uint8_t *data, size_t len)
{
    if (len < 4) return;

    // --- 第一组指令：cTWx (WiFi 控制) ---
    if (data[0] == 'c' && data[1] == 'T' && data[2] == 'W')
    {
        char cmd = data[3];
        switch (cmd)
        {
        case '1': // cTW1: 开启/唤醒 WiFi
        {
            Serial.println("[BLE CMD] cTW1: WakeUp WiFi (via wifi1_wake)");
            wifi1_wake();
            break;
        }

        case '2': // cTW2: 重启 WiFi
        {
            Serial.println("[BLE CMD] cTW2: Restart WiFi (via wifi1_restart)");
            wifi1_restart(); 
            break;
        }

        case '3': // cTW3: 关闭 WiFi
        {
            Serial.println("[BLE CMD] cTW3: Force WiFi OFF (via wifi1_force_off)");
            wifi1_force_off();
            break;
        }

        case '4': // cTW4-{json}: 配网 (SSID+Password)
        {
            Serial.println("[BLE CMD] cTW4: Pairing mode");
            // 格式: cTW4-{"ssid":"xxx","password":"yyy"}
            // 找到 '-' 分隔符，其后为 JSON
            const char *dash = (const char *)memchr(data, '-', len);
            if (dash && (dash - (const char *)data) == 4) {
                size_t json_len = len - 5;
                char json_buf[256];
                if (json_len >= sizeof(json_buf)) json_len = sizeof(json_buf) - 1;
                memcpy(json_buf, dash + 1, json_len);
                json_buf[json_len] = '\0';
                log_json_safe("[BLE CMD] JSON:", json_buf);

                // 不立即回复，由 PairTask 在成功处理后才回复 cTW-received
                pair_parse_async(json_buf);
            } else {
                Serial.println("[BLE CMD] cTW4: Invalid format, expected cTW4-{json}");
            }
            break;
        }

        case '5': // cTW5-{username},{otp}: 向 HTTP 服务器发送 username/otp 获取 MQTT 凭证
        {
            Serial.println("[BLE CMD] cTW5: Sending username & otp to get MQTT credentials");
            // 格式: cTW5-username,otp
            const char *dash = (const char *)memchr(data, '-', len);
            if (dash && (dash - (const char *)data) == 4) {
                size_t payload_len = len - 5;
                char payload[128];
                if (payload_len >= sizeof(payload)) payload_len = sizeof(payload) - 1;
                memcpy(payload, dash + 1, payload_len);
                payload[payload_len] = '\0';
                Serial.printf("[BLE CMD] cTW5 payload: %s\n", payload);

                // 不再立即回复，由任务在成功获取 MQTT 凭证后才回复
                pair_send_to_server_async(payload);
            } else {
                Serial.println("[BLE CMD] cTW5: Invalid format, expected cTW5-username,otp");
            }
            break;
        }

        case '7': // cTW7-{json}: 直连 WiFi + MQTT 重连（覆盖 cTW5 流程）
        {
            Serial.println("[BLE CMD] cTW7: Direct WiFi connect (repair mode)");
            // 格式: cTW7-{"ssid":"xxx","password":"yyy"}
            const char *dash = (const char *)memchr(data, '-', len);
            if (dash && (dash - (const char *)data) == 4) {
                size_t json_len = len - 5;
                char json_buf[256];
                if (json_len >= sizeof(json_buf)) json_len = sizeof(json_buf) - 1;
                memcpy(json_buf, dash + 1, json_len);
                json_buf[json_len] = '\0';
                log_json_safe("[BLE CMD] cTW7 JSON:", json_buf);

                // 交由 repair_mode.cpp 处理（含任务互斥）
                pair_repair_cTW7(json_buf);
            } else {
                Serial.println("[BLE CMD] cTW7: Invalid format, expected cTW7-{json}");
            }
            break;
        }

        case '8': 
        {
            Serial.println("[BLE CMD] cTW8: iPhone sensor pair start");
            iphone_sensor_pair_handle_ctw8();
            break;
        }

        case '9': 
        {
            Serial.println("[BLE CMD] cTW9: iPhone sensor config");
            const char *dash = (const char *)memchr(data, '-', len);
            if (dash && (dash - (const char *)data) == 4) {
                size_t json_len = len - 5;
                const char *json_start = dash + 1;

                iphone_sensor_pair_handle_ctw9(json_start, json_len);
                Serial.println("[BLE CMD] cTW9 accepted.");
            } else {
                Serial.println("[BLE CMD] cTW9: Invalid format, expected cTW9-{json}");
            }
            break;
        }
        
        default:
            break;
        }
    }
    // --- 第二组指令：cTIx (IO 控制) ---
    else if (data[0] == 'c' && data[1] == 'T' && data[2] == 'I')
    {
        char cmd1 = data[3];
        switch (cmd1)
        {
        case '1': // cTI1: 开启 IO 测试
        {
            // 保留测试入口实现，但在 BLE 量产链路中禁用，避免与 STM32 链路争用串口资源。
            Serial.println("[BLE CMD] cTI1 disabled: legacy IO test entry is blocked to avoid UART conflict");
            break;
        }

        case '2':
        {
            Serial.println("[BLE CMD] cTI2: Start io send to STM32");
            io_hardware_init_stm32();
            app_main1_stm32(); // 调用创建任务的函数
            break;
        }

        case '3':
        {
            Serial.println("[BLE CMD] cTI3: Start io send reset to STM32");
            io_send_data(CMD_RESET, NULL, 0);
            vTaskDelay(pdMS_TO_TICKS(300)); 
            sendTimestampToStm32();
            break;
        }
        
        default:
            break;
        }
    }
    // --- 第三组指令：cTAx (mDNS 访问控制) ---
    else if (data[0] == 'c' && data[1] == 'T' && data[2] == 'A')
    {
        char cmd = data[3];
        switch (cmd)
        {
        case '1': // cTA1: 重启 mDNS 目录访问
        {
            Serial.println("[BLE CMD] cTA1: Restart MdnsAccess");
            mdns_access_restart();
            break;
        }
        default:
            break;
        }
    }
}
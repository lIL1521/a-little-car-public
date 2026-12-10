#include "connect.h"
#include "system.h"
#include "esp_log.h"
#include "mdns.h"
#include "iphone_sensor.h"
#include <WiFiUdp.h>
#include <inttypes.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>

static const char *TAG = "mdns_gr";

#define MDNS_GR_HOSTNAME   "littlecar"
#define MDNS_GR_INSTANCE   "Little Car Sensor Group"

// ── UDP 监听配置 ──────────────────────────────────────────────
#define MDNS_GR_UDP_PORT    61913
#define MDNS_GR_UDP_BUF     1472

// ── 重试参数 ──────────────────────────────────────────────────
#define MDNS_RETRY_DELAY_MS  30000   // mDNS 初始化失败后重试间隔
#define UDP_BIND_BASE_MS     200     // UDP 绑定退避起始间隔

// ── 日志分离（接收不阻塞串口） ─────────────────────────────────
#define LOG_QUEUE_LEN      8       // 缓冲包数，满丢弃最旧

// 确保每次循环都重新读取全局变量，不受编译器优化影响
#define READ_NET_STATUS()  (*(volatile int *)&g_networkStatus)

/**
 * 判断网络是否就绪：g_networkStatus==1 或 WiFi 实际已连接（双保险）
 * Arduino ESP32 的 IP_EVENT 事件处理器可能不触发，
 * 仅靠 g_networkStatus 会导致 mDNS 永远无法启动。
 */
static inline bool is_network_ready(void) {
    if (READ_NET_STATUS() == 1) return true;
    return (WiFi.status() == WL_CONNECTED);
}

// ── mDNS 状态 ─────────────────────────────────────────────────
static bool s_mdns_inited = false;   // mdns_init() 是否已成功
static bool s_mdns_failed = false;   // 上次 init 是否失败（重试用）
static bool s_mdns_advertised = false; // 主机名/实例是否已设置
static bool s_mdns_netif_attached = false; // 网口是否已绑定
static bool s_mdns_self_init = false; // 是否本模块自己调用了 mdns_init()

// ── 日志分离：接收端只计数+入队，不阻塞 ────────────────────────
static volatile uint32_t s_recv_count = 0;  // 接收线程原子递增
static QueueHandle_t     s_log_queue  = NULL;

/**
 * 将 mDNS 绑定到 WiFi STA 网口并启用 IPv4 公告。
 * ser_mdns 可能跳过此步骤（当 mdns_is_running 为 true 时），
 * 因此 mdns_gr 自己初始化的场景必须主动绑定。
 */
static void mdns_gr_attach_netif(void)
{
    if (s_mdns_netif_attached) return;
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif) {
        esp_err_t err = mdns_netif_action(netif,
            (mdns_event_actions_t)(MDNS_EVENT_ENABLE_IP4 | MDNS_EVENT_ANNOUNCE_IP4));
        if (err == ESP_OK) {
            s_mdns_netif_attached = true;
            Serial.printf("[%s] mDNS netif attached (STA)\n", TAG);
        } else {
            Serial.printf("[%s] mDNS netif attach failed: %s\n", TAG, esp_err_to_name(err));
        }
    } else {
        Serial.printf("[%s] STA netif not found, will retry\n", TAG);
    }
}
// ================================================================
//  mDNS 域名广播任务
// ================================================================

static void mdns_gr_task(void *pvParameters) {
    int last_net_ready = -2;
    TickType_t mdns_retry_ticks = 0;

    while (1) {
        bool ready = is_network_ready();
        int net_ready = ready ? 1 : 0;
        int gns = READ_NET_STATUS();

        // 诊断：网络就绪状态变化时打印
        if (net_ready != last_net_ready) {
            Serial.printf("[%s] net_ready: %d → %d  (g_networkStatus=%d WiFi.status=%d inited=%d failed=%d adv=%d netif=%d)\n",
                     TAG, last_net_ready, net_ready, gns, WiFi.status(),
                     s_mdns_inited, s_mdns_failed, s_mdns_advertised, s_mdns_netif_attached);
        }

        if (net_ready == 1) {
            // ── 首次或重连时初始化 mDNS ──
            if (!s_mdns_inited && !s_mdns_failed) {
                if (g_mdns_initialized) {
                    // ser_mdns 已初始化，直接复用，但仍需确保网口绑定
                    s_mdns_inited = true;
                    s_mdns_self_init = false;
                    mdns_gr_attach_netif();
                    Serial.printf("[%s] mDNS already initialized by ser_mdns, reusing\n", TAG);
                } else {
                    Serial.printf("[%s] Network connected, initializing mDNS...\n", TAG);
                    esp_err_t err = mdns_init();
                    if (err == ESP_OK) {
                        s_mdns_inited = true;
                        s_mdns_self_init = true;
                        s_mdns_failed = false;
                        mdns_gr_attach_netif();
                        Serial.printf("[%s] mdns_init succeeded\n", TAG);
                    } else {
                        Serial.printf("[%s] mdns_init failed: %s\n", TAG, esp_err_to_name(err));
                        s_mdns_failed = true;
                        mdns_retry_ticks = xTaskGetTickCount();
                    }
                }
            }


            // ── init 失败后周期性重试（若 ser_mdns 已成功则直接复用） ──
            if (s_mdns_failed &&
                (xTaskGetTickCount() - mdns_retry_ticks) >= pdMS_TO_TICKS(MDNS_RETRY_DELAY_MS)) {
                if (g_mdns_initialized) {
                    s_mdns_inited = true;
                    s_mdns_self_init = false;
                    s_mdns_failed = false;
                    Serial.printf("[%s] mDNS now available via ser_mdns, reusing\n", TAG);
                } else {
                    Serial.printf("[%s] Retrying mdns_init...\n", TAG);
                    esp_err_t err = mdns_init();
                    if (err == ESP_OK) {
                        s_mdns_inited = true;
                        s_mdns_self_init = true;
                        mdns_gr_attach_netif();
                        s_mdns_failed = false;
                        Serial.printf("[%s] mdns_init succeeded on retry\n", TAG);
                    } else {
                        mdns_retry_ticks = xTaskGetTickCount();
                    }
                }
            }

        } else {
            // ── 网络断开 → 释放 mDNS（仅当由本模块初始化时才释放） ──
            if (s_mdns_inited && !g_mdns_initialized) {
                mdns_free();
                s_mdns_inited = false;
                s_mdns_advertised = false;
                s_mdns_netif_attached = false;
                s_mdns_self_init = false;
                Serial.printf("[%s] mDNS freed (network disconnected)\n", TAG);
            }
            s_mdns_inited = false;   // 重置状态，下次上线重新检测
            s_mdns_advertised = false;
            s_mdns_failed = false;
            s_mdns_netif_attached = false; // 网口绑定状态随网络断开失效
            s_mdns_self_init = false;

        }

        last_net_ready = net_ready;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

// ================================================================
//  iPhone SensorStream 二进制数据包 (84 字节, IMU float32 + GPS float64)
// ================================================================

#pragma pack(push, 1)
typedef struct {
    /* --- IMU 数据 (48 字节) --- */
    uint64_t imu_timestamp_ns; // 偏移 0:  8 字节
    float    accel[3];         // 偏移 8:  12 字节 (X, Y, Z)
    float    gyro[3];          // 偏移 20: 12 字节 (X, Y, Z)
    float    quat[4];          // 偏移 32: 16 字节 (X, Y, Z, W)

    /* --- GPS 数据 (36 字节) --- */
    uint64_t gps_timestamp_ns; // 偏移 48: 8 字节
    double   latitude;         // 偏移 56: 8 字节
    double   longitude;        // 偏移 64: 8 字节
    double   altitude;         // 偏移 72: 8 字节
    int32_t  gps_status;       // 偏移 80: 4 字节
} SensorStreamPacket_t;        // 总计: 84 字节
#pragma pack(pop)

static_assert(sizeof(SensorStreamPacket_t) == 84,
               "SensorStreamPacket_t must be 84 bytes");

// ── 日志任务输出（队列消费者，不阻塞接收） ────────────────────
#if SENSOR_SHARE_DEBUG
#define LOG_RATE_LIMIT_MS  50     // 20 包/秒上限（~35% 串口带宽，安全）

static void log_sensor_data(const SensorStreamPacket_t *pkt, float hz)
{
    if (!pkt) return;

    ESP_LOGI(TAG, "── SensorStream @ %.1fHz ──────────────────", hz);
    ESP_LOGI(TAG, "IMU ts=%llu  accel=(%.2f,%.2f,%.2f)m/s²  gyro=(%.4f,%.4f,%.4f)rad/s  quat=(%.3f,%.3f,%.3f,%.3f)",
             (unsigned long long)pkt->imu_timestamp_ns,
             pkt->accel[0], pkt->accel[1], pkt->accel[2],
             pkt->gyro[0], pkt->gyro[1], pkt->gyro[2],
             pkt->quat[0], pkt->quat[1], pkt->quat[2], pkt->quat[3]);
    ESP_LOGI(TAG, "GPS  ts=%llu  lat=%.4f  lon=%.4f  alt=%.1fm  status=%" PRId32,
             (unsigned long long)pkt->gps_timestamp_ns,
             pkt->latitude, pkt->longitude, pkt->altitude, pkt->gps_status);
}
#endif
// ================================================================
//  UDP 监听任务（端口 61913，接收 iPhone 传感器数据）
// ================================================================

static void mdns_gr_udp_task(void *pvParameters) {
    uint8_t buf[MDNS_GR_UDP_BUF];
    int     sock = -1;
    int     last_net_ready = -2;
    int     bind_fail_count = 0;
    TickType_t bind_fail_ticks = 0;

    while (1) {
        bool ready = is_network_ready();
        int net_ready = ready ? 1 : 0;

        // 诊断：网络就绪状态变化时打印
        if (net_ready != last_net_ready) {
            Serial.printf("[%s] UDP task net_ready: %d → %d (g_networkStatus=%d WiFi.status=%d sock=%d)\n",
                     TAG, last_net_ready, net_ready, READ_NET_STATUS(), WiFi.status(), sock);
        }

        if (net_ready == 1) {
            if (sock < 0) {
                // ── 指数退避：socket/bind 失败后递增等待 ──
                TickType_t now = xTaskGetTickCount();
                if (bind_fail_count > 0 &&
                    (now - bind_fail_ticks) < pdMS_TO_TICKS(MDNS_RETRY_DELAY_MS)) {
                    vTaskDelay(pdMS_TO_TICKS(50));
                    continue;
                }

                Serial.printf("[%s] socket bind attempt %d on port %d...\n",
                         TAG, bind_fail_count + 1, MDNS_GR_UDP_PORT);

                // 创建 UDP socket
                sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
                if (sock < 0) {
                    Serial.printf("[%s] socket() FAILED: errno=%d\n", TAG, errno);
                    bind_fail_count++;
                    bind_fail_ticks = now;
                    vTaskDelay(pdMS_TO_TICKS(1000));
                    continue;
                }

                // SO_REUSEADDR 允许地址重用
                int on = 1;
                setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

                // 绑定到 0.0.0.0:MDNS_GR_UDP_PORT
                struct sockaddr_in addr;
                memset(&addr, 0, sizeof(addr));
                addr.sin_family = AF_INET;
                addr.sin_addr.s_addr = INADDR_ANY;
                addr.sin_port = htons(MDNS_GR_UDP_PORT);

                if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
                    Serial.printf("[%s] bind() FAILED: errno=%d (%s)\n",
                             TAG, errno, strerror(errno));
                    close(sock);
                    sock = -1;
                    bind_fail_count++;
                    bind_fail_ticks = now;
                    uint32_t delay = (UDP_BIND_BASE_MS << (bind_fail_count - 1));
                    if (delay > MDNS_RETRY_DELAY_MS) delay = MDNS_RETRY_DELAY_MS;
                    vTaskDelay(pdMS_TO_TICKS(delay));
                    continue;
                }

                // 设为非阻塞
                int flags = fcntl(sock, F_GETFL, 0);
                fcntl(sock, F_SETFL, flags | O_NONBLOCK);

                // 打印本地地址确认绑定成功
                struct sockaddr_in local_addr;
                socklen_t local_addr_len = sizeof(local_addr);
                if (getsockname(sock, (struct sockaddr *)&local_addr, &local_addr_len) == 0) {
                    char local_ip[16];
                    inet_ntop(AF_INET, &local_addr.sin_addr, local_ip, sizeof(local_ip));
                    Serial.printf("[%s] UDP bound: %s:%d (fd=%d)\n",
                             TAG, local_ip, ntohs(local_addr.sin_port), sock);
                }

                bind_fail_count = 0;
            }

            if (sock >= 0) {
                // 接收数据（非阻塞）
                struct sockaddr_in from_addr;
                socklen_t from_len = sizeof(from_addr);
                int len = recvfrom(sock, buf, sizeof(buf), 0,
                                   (struct sockaddr *)&from_addr, &from_len);
                if (len > 0) {
                    char from_ip[16];
                    inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
                    uint16_t from_port = ntohs(from_addr.sin_port);

                    if (len == sizeof(SensorStreamPacket_t)) {
                        s_recv_count++;
                        SensorStreamPacket_t pkt;
                        memcpy(&pkt, buf, sizeof(pkt));
#if SENSOR_SHARE_DEBUG
                        printf("[DBG] mdns_gr_udp: calling iphone_sensor_share_feed(buf=%p, len=%u)\n",
                               (void*)buf, (unsigned)len);
#endif
                        if (s_log_queue) {
                            xQueueSend(s_log_queue, &pkt, 0);  // 满丢弃，不阻塞
                        }
                        // 通过 SPI 转发原始数据到 STM32（iphone_sensor_share 内部限速 60Hz）
                        iphone_sensor_share_feed(buf, (size_t)len);
                        vTaskDelay(1);  // ponytail: 让出 CPU，防传感器洪流饿死 IDLE 触发 WDT
#if SENSOR_SHARE_DEBUG
                        printf("[DBG] mdns_gr_udp: iphone_sensor_share_feed returned\n");
#endif
                    } else {
                        size_t print_len = (len < sizeof(buf) - 1) ? len : sizeof(buf) - 1;
                        buf[print_len] = '\0';
                        printf("[%s] UDP %d bytes (unknown format) from %s:%u\n"
                               ">>> %s\n",
                               TAG, len, from_ip, from_port, (const char *)buf);
                    }
                } else if (len < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                    // 发生错误，socket 可能失效，需要重建
                    Serial.printf("[%s] recvfrom error: errno=%d (%s), rebuilding socket\n",
                             TAG, errno, strerror(errno));
                    close(sock);
                    sock = -1;
                    bind_fail_count = 0; // 允许立即重试
                }
            }
        } else {
            if (sock >= 0) {
                close(sock);
                sock = -1;
                bind_fail_count = 0;
                Serial.printf("[%s] UDP socket closed (network disconnected)\n", TAG);
            }
        }

        last_net_ready = net_ready;
        vTaskDelay(pdMS_TO_TICKS(10)); // 10ms 轮询 = 100Hz，非阻塞 recvfrom 空轮询几乎无开销
    }
}

// ================================================================
//  日志分离任务（队列消费 + 频率统计）
// ================================================================
#if SENSOR_SHARE_DEBUG
static void mdns_gr_log_task(void *pvParameters)
{
    SensorStreamPacket_t pkt;
    uint32_t last_cnt  = 0;
    uint32_t last_ms   = millis();
    uint32_t last_log  = 0;

    while (1) {
        // portMAX_DELAY：有包才唤醒，空闲不空转
        if (s_log_queue && xQueueReceive(s_log_queue, &pkt, portMAX_DELAY) == pdTRUE) {
            uint32_t now = millis();

            // 计算实际接收频率（基于 s_recv_count，与日志消费速率无关）
            uint32_t cnt = s_recv_count;
            float hz = 0.0f;
            if (now > last_ms) {
                hz = (float)(cnt - last_cnt) * 1000.0f / (float)(now - last_ms);
            }

            // 每 5 秒重置频率统计窗口
            if (now - last_ms >= 5000) {
                last_cnt = cnt;
                last_ms  = now;
            }

            // 限速输出，串口不积压
            if (now - last_log >= LOG_RATE_LIMIT_MS) {
                log_sensor_data(&pkt, hz);
                last_log = now;
            }
        }
    }
}
#endif

// ================================================================
//  初始化入口
// ================================================================

void mdns_gr_init(void) {
    s_log_queue = xQueueCreate(LOG_QUEUE_LEN, sizeof(SensorStreamPacket_t));
    xTaskCreate(mdns_gr_task, "mdns_gr", 4096, NULL, 5, NULL);
    xTaskCreate(mdns_gr_udp_task, "mdns_gr_udp", 4096, NULL, 5, NULL);
    #if SENSOR_SHARE_DEBUG
    xTaskCreate(mdns_gr_log_task, "mdns_gr_log", 4096, NULL, 3, NULL);
    #endif
    ESP_LOGI(TAG, "mDNS GR tasks created (recv→queue→log decoupled).");
}
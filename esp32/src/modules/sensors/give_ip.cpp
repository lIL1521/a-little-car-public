#include "connect.h"
#include "system.h"
#include "mdns_resolver.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

#define MDNS_ACCESS_HOST    "yangguangdeiPhone.local"
#define MDNS_ACCESS_PORT    11325
#define MDNS_ACCESS_PATH    "/search"

#define MDNS_ACCESS_MAX_RETRY    3
#define MDNS_ACCESS_MAX_BACKOFF_MS  10000
#define MDNS_ACCESS_TIMEOUT_MS   5000
#define MDNS_ACCESS_TASK_STACK   4096
#define MDNS_ACCESS_TASK_PRIO    1
#define MDNS_ACCESS_TASK_NAME    "MdnsAccess"

// 详细诊断日志开关：改为 0 关闭
#define MDNS_ACCESS_VERBOSE     0
#if MDNS_ACCESS_VERBOSE
#define MDNS_LOG(...) Serial.printf(__VA_ARGS__)
#else
#define MDNS_LOG(...) do {} while(0)
#endif

static TaskHandle_t   s_mdns_access_handle = NULL;
static volatile bool  s_mdns_access_stop  = false;

/* 简单检测字符串是否为点分十进制 IP（而非主机名） */
static bool is_ip_address(const char *str)
{
    if (!str || *str == '\0') return false;
    for (const char *p = str; *p; p++) {
        if (!isdigit((unsigned char)*p) && *p != '.') return false;
    }
    return true;
}

static void mdns_access_task(void *pvParam)
{
    (void)pvParam;
    Serial.printf("[%s] Task started.\n", MDNS_ACCESS_TASK_NAME);

    // ── 1. 从 NVS 加载配置（cTW9 保存的），回退到宏 ──
    char hostname[128];
    uint16_t port = 0;
    pair_nvs_load_mdns_access(hostname, sizeof(hostname), &port);

    if (hostname[0] == '\0') {
        strlcpy(hostname, MDNS_ACCESS_HOST, sizeof(hostname));
        Serial.printf("[%s] Using default host: %s\n", MDNS_ACCESS_TASK_NAME, hostname);
    } else {
        Serial.printf("[%s] Using NVS host: %s\n", MDNS_ACCESS_TASK_NAME, hostname);
    }
    if (port == 0) {
        port = MDNS_ACCESS_PORT;
    }

    // ── 2. 指数退避重试循环（最多 3 次） ──
    char ip_str[16];
    int retry = 0;

    while (retry < MDNS_ACCESS_MAX_RETRY) {
        /* 检测停止请求 */
        if (s_mdns_access_stop) {
            Serial.printf("[%s] Stop requested, exiting.\n", MDNS_ACCESS_TASK_NAME);
            break;
        }

        ip_str[0] = '\0';

        // ── 2a. mDNS 解析（若已是 IP 地址则跳过） ──
        if (is_ip_address(hostname)) {
            strlcpy(ip_str, hostname, sizeof(ip_str));
            Serial.printf("[%s] Direct IP (skip mDNS): %s\n",
                          MDNS_ACCESS_TASK_NAME, ip_str);
        } else {
            esp_err_t err = mdns_resolve_host(hostname, MDNS_ACCESS_TIMEOUT_MS,
                                              ip_str, sizeof(ip_str));
            if (err != ESP_OK) {
                uint32_t delay_ms = (1UL << retry) * 1000;  // 1s, 2s, 4s
                if (delay_ms > MDNS_ACCESS_MAX_BACKOFF_MS) delay_ms = MDNS_ACCESS_MAX_BACKOFF_MS;
                Serial.printf("[%s] mDNS resolve fail (retry %d/%d, wait %ums): %s\n",
                              MDNS_ACCESS_TASK_NAME, retry + 1, MDNS_ACCESS_MAX_RETRY,
                              delay_ms, esp_err_to_name(err));
                retry++;
                if (retry < MDNS_ACCESS_MAX_RETRY) {
                    vTaskDelay(pdMS_TO_TICKS(delay_ms));
                }
                continue;
            }
            Serial.printf("[%s] mDNS resolved: %s -> %s\n",
                          MDNS_ACCESS_TASK_NAME, hostname, ip_str);
        }

        // ── 2b. HTTP GET /search（原生 socket）──
        MDNS_LOG("[%s] Connecting to %s:%u ...\n",
                 MDNS_ACCESS_TASK_NAME, ip_str, port);

        int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock < 0) {
            MDNS_LOG("[%s] socket() failed, errno=%d\n",
                      MDNS_ACCESS_TASK_NAME, errno);
            retry++;
            if (retry < MDNS_ACCESS_MAX_RETRY) { vTaskDelay(pdMS_TO_TICKS(1000)); }
            continue;
        }

        struct sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port   = htons(port);
        inet_pton(AF_INET, ip_str, &addr.sin_addr);

        // 设置 8s 收发超时
        struct timeval tv = { .tv_sec = 8, .tv_usec = 0 };
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            MDNS_LOG("[%s] connect() fail, errno=%d (retry %d/%d): %s:%u\n",
                      MDNS_ACCESS_TASK_NAME, errno,
                      retry + 1, MDNS_ACCESS_MAX_RETRY, ip_str, port);
            close(sock);
            retry++;
            if (retry < MDNS_ACCESS_MAX_RETRY) { vTaskDelay(pdMS_TO_TICKS(1000)); }
            continue;
        }
        MDNS_LOG("[%s] TCP connected\n", MDNS_ACCESS_TASK_NAME);

        // 构建 HTTP 请求
        char req[512];
        int req_len = snprintf(req, sizeof(req),
            "GET /search HTTP/1.1\r\n"
            "Host: %s:%u\r\n"
            "User-Agent: ESP32-MdnsAccess/1.0\r\n"
            "Accept: */*\r\n"
            "Connection: close\r\n"
            "\r\n",
            hostname, port);

        MDNS_LOG("[%s] Sending req: [%s]\n", MDNS_ACCESS_TASK_NAME, req);

        int sent = write(sock, req, req_len);
        if (sent != req_len) {
            MDNS_LOG("[%s] write() sent %d/%d, errno=%d\n",
                      MDNS_ACCESS_TASK_NAME, sent, req_len, errno);
            close(sock);
            retry++;
            if (retry < MDNS_ACCESS_MAX_RETRY) { vTaskDelay(pdMS_TO_TICKS(1000)); }
            continue;
        }
        MDNS_LOG("[%s] Request sent (%d bytes)\n", MDNS_ACCESS_TASK_NAME, sent);

        // 读取完整响应（带重试，最多等 8s）
        String rawResp;
        {
            char buf[128];
            unsigned long last_data = millis();
            while (millis() - last_data < 8000) {
                int n = read(sock, buf, sizeof(buf) - 1);
                if (n > 0) {
                    buf[n] = '\0';
                    rawResp += String(buf);
                    last_data = millis();  // 收到数据就延长超时
                } else if (n == 0) {
                    MDNS_LOG("[%s] read: peer closed\n",
                              MDNS_ACCESS_TASK_NAME);
                    break;
                } else {
                    int e = errno;
                    if (e == EAGAIN || e == EWOULDBLOCK) {
                        vTaskDelay(pdMS_TO_TICKS(100));
                        continue;
                    }
                    MDNS_LOG("[%s] read error, errno=%d\n",
                              MDNS_ACCESS_TASK_NAME, e);
                    break;
                }
            }
        }
        close(sock);
        MDNS_LOG("[%s] Total received: %d bytes\n",
                  MDNS_ACCESS_TASK_NAME, rawResp.length());

        // 解析状态行
        int http_code = 0;
        int s1 = 0, s2 = 0;
        if (sscanf(rawResp.c_str(), "HTTP/%d.%d %d", &s1, &s2, &http_code) < 3) {
            sscanf(rawResp.c_str(), "HTTP/%d %d", &s1, &http_code);
        }

        MDNS_LOG("[%s] HTTP response: code=%d  raw=[%s]\n",
                  MDNS_ACCESS_TASK_NAME, http_code, rawResp.c_str());

        if (http_code == 200) {
            Serial.printf("[%s] Success (200), done.\n", MDNS_ACCESS_TASK_NAME);
            break;
        } else if (http_code == 404) {
            Serial.printf("[%s] 404 Not Found, abort (no retry).\n", MDNS_ACCESS_TASK_NAME);
            break;
        } else {
            uint32_t delay_ms = (1UL << retry) * 1000;
            if (delay_ms > MDNS_ACCESS_MAX_BACKOFF_MS) delay_ms = MDNS_ACCESS_MAX_BACKOFF_MS;
            Serial.printf("[%s] HTTP error (retry %d/%d, wait %ums): code=%d\n",
                          MDNS_ACCESS_TASK_NAME, retry + 1, MDNS_ACCESS_MAX_RETRY,
                          delay_ms, http_code);
            retry++;
            if (retry < MDNS_ACCESS_MAX_RETRY) {
                vTaskDelay(pdMS_TO_TICKS(delay_ms));
            }
            continue;
        }
    }

    // ── 3. 清理退出 ──
    s_mdns_access_handle = NULL;
    s_mdns_access_stop = false;
    Serial.printf("[%s] Task exiting.\n", MDNS_ACCESS_TASK_NAME);
    vTaskDelete(NULL);
}

 void mdns_access_start(void)
{
    if (s_mdns_access_handle != NULL) {
        Serial.printf("[%s] Already running.\n", MDNS_ACCESS_TASK_NAME);
        return;
    }

    s_mdns_access_stop = false;
    BaseType_t ret = xTaskCreatePinnedToCore(
        mdns_access_task,
        MDNS_ACCESS_TASK_NAME,
        MDNS_ACCESS_TASK_STACK,
        NULL,
        MDNS_ACCESS_TASK_PRIO,
        &s_mdns_access_handle,
        1  // Core 1
    );

    if (ret != pdPASS) {
        Serial.printf("[%s] Failed to create task.\n", MDNS_ACCESS_TASK_NAME);
        s_mdns_access_handle = NULL;
    }
}

void mdns_access_stop(void)
{
    if (s_mdns_access_handle == NULL) return;

    s_mdns_access_stop = true;
    TickType_t timeout = pdMS_TO_TICKS(2000);
    while (s_mdns_access_handle != NULL && timeout > 0) {
        vTaskDelay(pdMS_TO_TICKS(10));
        timeout -= pdMS_TO_TICKS(10);
    }
    if (s_mdns_access_handle != NULL) {
        Serial.printf("[%s] Force delete.\n", MDNS_ACCESS_TASK_NAME);
        vTaskDelete(s_mdns_access_handle);
        s_mdns_access_handle = NULL;
    }
    s_mdns_access_stop = false;
}

void mdns_access_restart(void)
{
    mdns_access_stop();
    mdns_access_start();
}
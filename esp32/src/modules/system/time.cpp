#include "system.h"
#include "io.h"
#include <time.h>
#include <sys/time.h>
#include <stdlib.h>

int g_failCount = 0;
bool g_timeSynced = false;
bool g_ntpConfigured = false;
uint32_t g_lastAttemptMs = 0;
bool g_timezoneConfigured = false;

static bool g_waitingOfflineTs = false;
static bool g_waitingOnlineTs = false;
static uint32_t g_waitReqStartMs = 0;
static bool g_prevWifiConnected = false;
static bool g_onlineSyncTriggered = false;
static bool g_offlineCheckTriggered = false;
static const uint32_t kUartTimeSyncTimeoutMs = 1000U;
static const uint32_t kTimeReqRetryIntervalMs = 1000U;
static uint32_t g_lastReqAttemptMs = 0U;

static WiFiUDP udp;
static const char* ntpServers[] = { "ntp.aliyun.com", "ntp1.aliyun.com" };
static const size_t ntpServerCount = sizeof(ntpServers) / sizeof(ntpServers[0]);
static size_t g_ntpServerIdx = 0;
static const int ntpPort = 123;
static const int ntpPort1 = 6603;
static const int ntpPacketSize = 48;
static const uint32_t responseTimeout = 2000;  // 等待响应超时（毫秒）

TaskHandle_t g_timeSyncTaskHandle = NULL;

static bool isUartHeartbeatReady();

static void ensureTimezoneConfigured() {
  if (g_timezoneConfigured) {
    return;
  }

  // 使用 POSIX TZ 规则固定为东八区（UTC+8，无夏令时）。
  setenv("TZ", "CST-8", 1);
  tzset();
  g_timezoneConfigured = true;
  Serial.println("[TIME] Timezone configured: UTC+8 (CST-8)");
}

static uint32_t localTimestampSec() {
  time_t now = time(nullptr);
  return (now > 0) ? (uint32_t)now : 0U;
}

static uint32_t absDiffSec(uint32_t a, uint32_t b) {
  return (a >= b) ? (a - b) : (b - a);
}

static void applyLocalTimestamp(uint32_t ts) {
  if (ts == 0U) return;
  struct timeval tv = { .tv_sec = (time_t)ts, .tv_usec = 0 };
  settimeofday(&tv, nullptr);
  g_timeSynced = true;
}

void sendTimestampToStm32(void) {
  char payload[24] = {0};
  uint32_t nowTs = localTimestampSec();
  snprintf(payload, sizeof(payload), "T:%lu", (unsigned long)nowTs);
  
  if (isUartHeartbeatReady()) {
      io_send_data(CMD_TIME_DATA, (uint8_t *)payload, (uint16_t)strlen(payload));
      Serial.printf("[TIME] Sent timestamp to STM32: %s\n", payload);
  } else {
      Serial.println("[TIME] Failed to send timestamp to STM32 (UART not ready)");
  }
}
static bool sendTimeRequestToStm32(bool offlineMode) {
  uint32_t nowMs = millis();
  if (g_lastReqAttemptMs != 0U && (nowMs - g_lastReqAttemptMs) < kTimeReqRetryIntervalMs) {
    return false;
  }

  g_lastReqAttemptMs = nowMs;

  if (!isUartHeartbeatReady()) {
    return false;
  }

  uint8_t mode = offlineMode ? 0x02U : 0x01U;
  int ret = io_SendPacket_Min(CMD_TIME_REQ, &mode, 1);
  if (ret != 0 || !isUartHeartbeatReady()) {
    Serial.println("[TIME] Time request send skipped/failed (UART link not ready)");
    return false;
  }

  Serial.printf("[TIME] Time request sent to STM32, mode=0x%02X\n", (unsigned int)mode);
  g_waitReqStartMs = millis();
  return true;
}

static bool isUartHeartbeatReady() {
  return (Uart_Connected_Flag != 0U);
}

static void runOnlineCalibration(void) {
  if (WiFi.status() != WL_CONNECTED || !g_timeSynced) {
    return;
  }

  if (!isUartHeartbeatReady()) {
    return;
  }

  // 联网后仅触发一次在线校对，不做周期重复请求。
  if (!g_onlineSyncTriggered && !g_waitingOnlineTs) {
    if (sendTimeRequestToStm32(false)) {
      g_waitingOnlineTs = true;
      g_onlineSyncTriggered = true;
    }
  }
}

static void runOfflineCalibration(void) {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  if (!isUartHeartbeatReady()) {
    return;
  }

  // 断网后仅触发一次离线对时请求，由回调内比较后决定是否校准。
  if (!g_offlineCheckTriggered && !g_waitingOfflineTs) {
    if (sendTimeRequestToStm32(true)) {
      g_waitingOfflineTs = true;
      g_offlineCheckTriggered = true;
    }
  }
}

static void processTimeSyncFSM(void) {
  bool wifiConnected = (WiFi.status() == WL_CONNECTED);

  // 等待 STM32 响应时若链路已断开，立即退出等待，避免重复走发送失败路径。
  if ((g_waitingOfflineTs || g_waitingOnlineTs) && !isUartHeartbeatReady()) {
    g_waitingOfflineTs = false;
    g_waitingOnlineTs = false;
    g_waitReqStartMs = 0U;
  }

  // 网络状态切换后重置单次触发标志，保证每次“联网/断网”事件最多执行一次。
  if (wifiConnected != g_prevWifiConnected) {
    if (wifiConnected) {
      g_onlineSyncTriggered = false;
      g_waitingOfflineTs = false;
    } else {
      g_offlineCheckTriggered = false;
      g_waitingOnlineTs = false;
    }
    g_waitReqStartMs = 0U;
    g_prevWifiConnected = wifiConnected;
  }

  runOnlineCalibration();
  runOfflineCalibration();

  if ((g_waitingOfflineTs || g_waitingOnlineTs) && g_waitReqStartMs != 0U) {
    if (millis() - g_waitReqStartMs > kUartTimeSyncTimeoutMs) {
      Serial.println("[TIME] UART time sync wait timeout (>1s), clear pending request");
      g_waitingOfflineTs = false;
      g_waitingOnlineTs = false;
      g_waitReqStartMs = 0U;
    }
  }
}

// 原始变量（已存在，无需重复定义）
// namespace {
//   bool g_timeSynced = false;
//   bool g_ntpConfigured = false;
//   uint32_t g_lastAttemptMs = 0;
//   uint8_t g_failCount = 0;
// }

// 原始重试间隔计算函数
uint32_t retryIntervalMs() {
  uint32_t interval = 5000UL << (g_failCount > 4 ? 4 : g_failCount);
  return interval > 60000UL ? 60000UL : interval;
}

// 发送 NTP 请求包
static void sendNTPRequest() {
  uint8_t buffer[ntpPacketSize] = {0};
  buffer[0] = 0b11100011;  // LI=0, Version=4, Mode=3 (client)

  // 增加错误检查：DNS解析或Socket开启失败
  if (udp.beginPacket(ntpServers[g_ntpServerIdx], ntpPort) != 1) {
    Serial.printf("[TIME] Error: DNS resolve failed or socket busy (%s)\n",
                  ntpServers[g_ntpServerIdx]);
    return;
  }
  
  udp.write(buffer, ntpPacketSize);
  
  // 增加错误检查：发送失败
  if (udp.endPacket() != 1) {
    Serial.println("[TIME] Error: Failed to send UDP packet");
    return;
  }
  
  Serial.println("[TIME] NTP request sent..."); // 调试：确认已发送
}

// 解析 NTP 响应并设置系统时间
static bool parseNTPResponse() {
  uint8_t buffer[ntpPacketSize];
  int len = udp.read(buffer, ntpPacketSize);
  if (len < ntpPacketSize) return false;

  // 提取传输时间戳（位于偏移 40 字节的 4 字节整数部分）
  uint32_t secsSince1900 = (buffer[40] << 24) | (buffer[41] << 16) |
                           (buffer[42] << 8)  | buffer[43];
  const uint32_t seventyYears = 2208988800UL;  // 1900～1970 秒数
  if (secsSince1900 < seventyYears) {
    return false;
  }
  time_t unixTime = secsSince1900 - seventyYears;

  struct timeval tv = { .tv_sec = unixTime, .tv_usec = 0 };
  settimeofday(&tv, nullptr);
  return true;
}

// 时间同步主函数（保留原始接口）
void syncTimeIfNeeded() {
  ensureTimezoneConfigured();

  if (g_timeSynced) {
    processTimeSyncFSM();
    return;
  }
  
  // 检查WiFi连接
  if (WiFi.status() != WL_CONNECTED) {
    processTimeSyncFSM();
    // Serial.println("[TIME] WiFi not connected"); // 可选：过于频繁可不打印
    return;
  }

  uint32_t now = millis();

  if (!g_ntpConfigured) {
    // 修改：绑定本地随机端口，而非 ntpPort (123)
    if (udp.begin(ntpPort1)) {
      g_ntpConfigured = true;
      Serial.println("[TIME] UDP client started");
    } else {
      Serial.println("[TIME] UDP begin failed");
      return;
    }
  }

  // 1. 检查响应
  if (udp.parsePacket() >= ntpPacketSize) {
    if (parseNTPResponse()) {
      g_timeSynced = true;
      g_failCount = 0;
      Serial.println("[TIME] NTP synced successfully!");
      // NTP 同步成功后立即将时间下发给 STM32，无需等待下一次校准周期
      sendTimestampToStm32();
      processTimeSyncFSM();
      return;
    } else {
      Serial.println("[TIME] Parse response failed");
      udp.flush();
    }
  }

  // 2. 超时检测
  static uint32_t lastSendTime = 0;
  if (lastSendTime != 0 && now - lastSendTime > responseTimeout) {
    if (!g_timeSynced && g_failCount < 15) {
      g_failCount++;
      Serial.printf("[TIME] Timeout, retry count: %d\n", g_failCount);
    // 超时 → 切换到下一个备用 NTP 服务器
    g_ntpServerIdx = (g_ntpServerIdx + 1) % ntpServerCount;
    Serial.printf("[TIME] Switch NTP server -> %s\n", ntpServers[g_ntpServerIdx]);
    }
    lastSendTime = 0; 
  }

  // 3. 发起新请求
  uint32_t interval = retryIntervalMs();
  
  // 如果是首次尝试(上次时间为0)，或者超过重试间隔
  bool shouldSend = (g_lastAttemptMs == 0) || (now - g_lastAttemptMs >= interval);

  if (shouldSend) {
    g_lastAttemptMs = now;
    sendNTPRequest();
    lastSendTime = now;
  }

  processTimeSyncFSM();
}

bool isTimeSynced() { return g_timeSynced; }

void resetTimeSyncState() {
  g_timeSynced = false;
  g_ntpConfigured = false;
  g_lastAttemptMs = 0;
  g_timezoneConfigured = false;
  g_failCount = 0;
  g_waitingOfflineTs = false;
  g_waitingOnlineTs = false;
  g_waitReqStartMs = 0;
  g_prevWifiConnected = (WiFi.status() == WL_CONNECTED);
  g_onlineSyncTriggered = false;
  g_offlineCheckTriggered = false;
  g_lastReqAttemptMs = 0U;
  udp.stop();
}

extern "C" void TimeSync_OnStm32TimeRequest(uint8_t cmd, const uint8_t *payload, uint16_t len) {
  (void)cmd;
  (void)payload;
  (void)len;
  if (!isUartHeartbeatReady()) {
    return;
  }
  sendTimestampToStm32();
}

extern "C" void TimeSync_OnStm32Timestamp(uint32_t timestamp_sec) {
  if (!isUartHeartbeatReady()) {
    g_waitingOfflineTs = false;
    g_waitingOnlineTs = false;
    g_waitReqStartMs = 0U;
    return;
  }

  uint32_t localTs = localTimestampSec();
  const uint32_t kMinValidUnixTs = 1700000000U; // 2023-11-14 之后视为有效时间
  const uint32_t kApplyDeltaSec = 1U;

  if (g_waitingOfflineTs) {
    bool localInvalid = (localTs < kMinValidUnixTs);
    bool stm32Valid = (timestamp_sec >= kMinValidUnixTs);
    bool driftTooLarge = (absDiffSec(localTs, timestamp_sec) >= kApplyDeltaSec);

    // 断网时以 STM32 为基准：本地时间无效或两端时间差较大时，采用 STM32 时间。
    if (stm32Valid && (localInvalid || driftTooLarge)) {
      applyLocalTimestamp(timestamp_sec);
    }
    g_waitingOfflineTs = false;
    g_waitReqStartMs = 0U;
    return;
  }

  if (g_waitingOnlineTs) {
    uint32_t delta = absDiffSec(localTs, timestamp_sec);
    if (delta >= kApplyDeltaSec) {
      // 在线时以 ESP32(NTP)为准，只要两端相差 >=1 秒就下发校准。
      sendTimestampToStm32();
    }

    g_waitingOnlineTs = false;
    g_waitReqStartMs = 0U;
  }
}
// 新增任务函数
void TimeSyncTask(void * pvParameters) {
  (void)pvParameters;
  while (1) {
        syncTimeIfNeeded();

    vTaskDelay(100 / portTICK_PERIOD_MS);
    }
}

// 网络就绪通知：重置 NTP 状态，强制发起新同步
// 注意：此函数不调用 udp.stop()，因为可能在 WiFi 已重新初始化后被调用
// （此时旧 UDP PCB 已被 WiFi 射频关闭销毁，调用 udp.stop() 会操作悬空指针）
void notifyNetworkUp() {
    Serial.printf("[TIME] Network up, force NTP sync (wasSynced=%d).\n", g_timeSynced);
    g_timeSynced = false;              // 允许 NTP 覆盖之前的 STM32 时间
    g_lastAttemptMs = 0;               // 立即允许新 NTP 请求
    g_failCount = 0;                   // 清失败计数
}

// 在 WiFi 射频关闭前调用，安全释放 UDP 资源，避免 lwIP 堆损坏
void ntp_stop_udp(void) {
    if (g_ntpConfigured) {
        g_ntpConfigured = false;
        udp.stop();                    // lwIP 仍在运行，安全释放
        Serial.println("[TIME] UDP stopped before WiFi power cycle");
    }
}

// 新增启动函数
void startTimeSyncBackground() {
    if (g_timeSynced || g_timeSyncTaskHandle != NULL) return;

    xTaskCreatePinnedToCore(
        TimeSyncTask,
        "TimeSync",
        4096,
        NULL,
        3,
        &g_timeSyncTaskHandle,
        1 // 核心ID: 1 为应用核心
    );
}
#include "./connect.h"
#include "./system.h"
char ssid[32] = "test";
char password[64] = "test";

int g_networkStatus = 0;

volatile bool wifi_forced_off = false;
volatile bool ever_connected = false;
static uint32_t disconnect_start_ms = 0;
volatile bool off_logged = false;

volatile bool connect_requested = false;

void wifi_connect(const char* ssid, const char* password) {
    if (wifi_forced_off) return;

    Serial.println("[WiFi] Connecting to WiFi...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    const uint32_t timeout_ms = 10000; // 10秒连接超时
    uint32_t start = millis();

    while (WiFi.status() != WL_CONNECTED) {
        vTaskDelay(100 / portTICK_PERIOD_MS);
        Serial.print(".");

        if (millis() - start >= timeout_ms) {
            Serial.println("\n[WiFi] Connection timeout. Turning WiFi OFF.");
            WiFi.disconnect(true, true);
            WiFi.mode(WIFI_OFF);
            wifi_forced_off = true; 
            off_logged = false;
            
            g_networkStatus = -1; 
            return;
        }
    }
    g_networkStatus = 0; 
    
    ever_connected = true;
    disconnect_start_ms = 0;
    Serial.println("\n[WiFi] Connected! IP address: " + WiFi.localIP().toString());
}

static bool checkInternetAccess() {
    WiFiClient client;
    client.setTimeout(1); // 1秒超时
    bool result = client.connect("www.msftconnecttest.com", 80);
    if (result) {
        client.stop();
    }
    return result;
}

void wifi_monitor()
{
    static wl_status_t last_status = WL_IDLE_STATUS;
    
    // 初始检测相关变量
    static uint32_t check_start_ms = 0;
    static int initial_check_count = 0;
    
    // 后台重试相关变量
    static uint32_t last_retry_ms = 0;
    static int background_retry_count = 0;

    // === 1. WiFi 状态变化检测 ===
    wl_status_t current_status = WiFi.status();

    // 情况 A: WiFi 刚连接上 (状态变化: 断开 -> 连接)
    if (current_status == WL_CONNECTED && last_status != WL_CONNECTED) {
        g_networkStatus = 0;       // 重置为未验证
        check_start_ms = millis(); // 记录起始时间
        initial_check_count = 0;   // 清零初始计数
        background_retry_count = 0;// 清零后台重试计数
        disconnect_start_ms = 0;
        ever_connected = true;
        Serial.println("[WiFi] Connected! Starting initial network check...");
    }
    // 情况 B: WiFi 刚断开 (状态变化: 连接 -> 断开)
    else if (current_status != WL_CONNECTED && last_status == WL_CONNECTED) {
        g_networkStatus = -1;
        Serial.println("[WiFi] Disconnected.");
    }
    
    last_status = current_status;

    // === 2. WiFi 已连接时的逻辑 ===
    if (current_status == WL_CONNECTED) {
        uint32_t now = millis();

        // --- 阶段一: 初始检测 (状态为 0) ---
        // 逻辑: 10秒窗口内，快速检测3次
        if (g_networkStatus == 0) {
            if (now - check_start_ms <= 10000) {
                // 每 3 秒检测一次
                if (initial_check_count < 3 && now - check_start_ms >= (initial_check_count * 3000)) {
                    initial_check_count++;
                    Serial.printf("[Net] Initial check attempt %d/3\n", initial_check_count);
                    
                    if (checkInternetAccess()) {
                        g_networkStatus = 1;
                        Serial.println("[Net] Success! Network is up.");
                        notifyNetworkUp(); // 重置 NTP 状态，强制重新同步时间
                    } else if (initial_check_count >= 3) {
                        // 初始3次全失败
                        g_networkStatus = -1;
                        last_retry_ms = now; // 记录失败时刻，作为后台重试的起点
                        Serial.println("[Net] Initial checks failed. Will retry in background (60s later).");
                    }
                }
            } else {
                // 10秒窗口结束仍未成功
                if (g_networkStatus == 0) {
                    g_networkStatus = -1;
                    last_retry_ms = now;
                }
            }
        }
        
        // --- 阶段二: 后台重试 (状态为 -1) ---
        // 逻辑: 以后台方式每60秒重试一次，最多3次
        else if (g_networkStatus == -1) {
            // 只有当重试次数未用完时才执行
            if (background_retry_count < 3) {
                if (now - last_retry_ms >= 60000) {
                    background_retry_count++;
                    last_retry_ms = now; // 重置计时器
                    Serial.printf("[Net] Background retry attempt %d/3...\n", background_retry_count);
                    
                    if (checkInternetAccess()) {
                        g_networkStatus = 1;
                        Serial.println("[Net] Internet recovered during background retry!");
                        notifyNetworkUp(); // 网络恢复，重置 NTP 状态强制同步
                    } else {
                        // 如果第3次重试也失败了，打印最终放弃日志
                        if (background_retry_count >= 3) {
                            Serial.println("[Net] All background retries failed. Giving up network check.");
                        }
                    }
                }
            }
            // 如果 background_retry_count >= 3，此代码块将不再执行任何操作，停止检测
        }
        
        return;
    }

    // === 3. WiFi 断开后的处理 (原有逻辑) ===
    if (!ever_connected) return;

    if (disconnect_start_ms == 0) {
        disconnect_start_ms = millis();
        Serial.println("[WiFi] Link lost, start disconnect timer...");
        return;
    }

    const uint32_t drop_timeout_ms = 10000;
    if (millis() - disconnect_start_ms >= drop_timeout_ms) {
        Serial.println("[WiFi] Disconnected too long. Turning WiFi OFF.");
        WiFi.disconnect(true, true);
        WiFi.mode(WIFI_OFF);
        wifi_forced_off = true;
        off_logged = false;
    }
}

void wifi_service() {
    if (wifi_forced_off) {
        if (!off_logged) {
            Serial.println("[WiFi] Forced OFF, monitor stopped.");
            off_logged = true;
        }
        return;
    }
    wifi_monitor();
}

void wifi_restart() {
    // 重置所有状态变量
    wifi_forced_off = false;
    ever_connected = false;
    disconnect_start_ms = 0;
    off_logged = false;
    
    // 确保 WiFi 模式开启
    WiFi.mode(WIFI_STA);
    
    // 设置连接请求标志，让 WiFi 任务去处理连接
    connect_requested = true;
}

void wifiTask(void *pvParameters) {
    connect_requested = true;

    while (1) {
        if (connect_requested) {
            connect_requested = false;  
            wifi_connect(ssid, password); 
        }
        
        wifi_service();          // 监控状态
        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
}

void wifi_setup() {
    xTaskCreatePinnedToCore(
        wifiTask,          // 任务函数
        "WiFiConnectTask",        // 任务名称
        8192,              // 堆栈大小（字节，根据实际调整）
        NULL,              // 任务参数（无需传递）
        3,                 // 优先级（1较低，数值越大优先级越高）
        NULL,              // 任务句柄（不需要）
        0                  // 核心ID：0（通常协议栈在核心0）
    );
}

//TODO：添加关于信号强度的监控和自动重连机制
//TODO:当前wifi提示做的不好，再次断开并连接始终无提示，等待修复这个bug
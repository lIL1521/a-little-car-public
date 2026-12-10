#ifndef SYSTEM_H
#define SYSTEM_H
#include "drivers.h"

typedef struct {
    uint32_t free_heap;       // 剩余堆内存
    uint8_t  cpu_usage;       // CPU 占用百分比 (0-100)
    uint8_t  cpu_temp;        // CPU 温度 (可选，部分芯片支持)
} SystemStatus_t;

class SystemMonitor {
public:
    SystemMonitor();

    // 初始化监控器 (启动后台任务)
    void begin();

    // 获取当前系统状态快照
    SystemStatus_t getStatus();

    // 打印状态到串口
    void printStatus();

private:
    // 用于计算 CPU 占用率的变量
    unsigned long _last_idle_time;
    unsigned long _last_total_time;
    
    // 内部计算函数
    float calculateCPUUsage();
};

void MonitorTask(void *parameter);

//part1-系统监控

#include <WiFiUdp.h>

void syncTimeIfNeeded();
void resetTimeSyncState();
void startTimeSyncBackground();
void notifyNetworkUp();   // 网络连通时调用，重置 NTP 状态发起新同步
void ntp_stop_udp(void);   // 在 WiFi 射频关闭前调用，安全释放 UDP 避免悬空指针

bool isTimeSynced(void);

//part2-时间同步

//part3-电压监测
void startVoltageMonitor(void);

//part4-NVS 持久化存储（断电不丢失）
void pair_nvs_init(void);
void pair_mqtt_nvs_save(void);
void pair_wifi_nvs_save(void);
void pair_wifi_nvs_load(void);

// NVS: iPhone 传感器配置（统一入口，避免各模块重复 Preferences 代码）
void pair_nvs_save_sensor(const char *ip, uint16_t port);
void pair_nvs_load_sensor(char *ip, size_t ip_size, uint16_t *port);

// NVS: mDNS 访问配置（cTW9 保存的 .local 域名 + 端口，供 MdnsAccess 任务使用）
void pair_nvs_save_mdns_access(const char *host, uint16_t port);
void pair_nvs_load_mdns_access(char *host, size_t host_size, uint16_t *port);

//part5-MQTT move 指令解析与 UART 转发（浮点接口，不依赖 ArduinoJson）
// Core 1: JSON 解析后调用 move_control_send 入队
// Core 0: MoveCtrlTask 出队、限频、检查 UART 连接、发送
void        move_control_init(void);
const char *move_control_send(float speed, float speed_x, float speed_y, float steering);

void fpu_test(); // 浮点运算测试函数，测量性能

//part6-全局 mDNS 初始化状态（避免 ser_mdns 与 mdns_gr 并发 init）
extern volatile bool g_mdns_initialized;

void mdns_access_start();

#endif
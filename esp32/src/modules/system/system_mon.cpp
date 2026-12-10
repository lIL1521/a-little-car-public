#include "./system.h"
#include <esp_task_wdt.h> // IDF 接口

SystemMonitor::SystemMonitor() {
    _last_idle_time = 0;
    _last_total_time = 0;
}

void SystemMonitor::begin() {
    // 目前不需要特殊的初始化配置
    Serial.println("[SysMonitor] Initialized.");
}


float SystemMonitor::calculateCPUUsage() {
    // 获取 IDLE 任务(任务0和任务1，对应双核) 的运行时间
    TaskStatus_t idle_task_0, idle_task_1;
    static unsigned long last_check_time = 0;
    static float last_cpu_usage = 0;
    if (millis() - last_check_time < 1000) {
        return last_cpu_usage;
    }
    
    return 0.0;
}

SystemStatus_t SystemMonitor::getStatus() {
    SystemStatus_t status;
    
    // 1. 获取内存 (这是最准确的)
    status.free_heap = ESP.getFreeHeap();
    status.cpu_usage = 0; 

    return status;
}

void SystemMonitor::printStatus() {
    SystemStatus_t status = getStatus();
    
    Serial.println(F("------ System Monitor ------"));
    Serial.printf("Free Heap  : %d bytes\n", status.free_heap);
    
    // 这里的 Heap 碎片率也很重要
    Serial.printf("Max Alloc  : %d bytes\n", ESP.getMaxAllocHeap()); 
    Serial.printf("Min Free   : %d bytes\n", ESP.getMinFreeHeap());
    Serial.println(F("----------------------------"));
}

SystemMonitor sysMonitor;

void MonitorTask(void *parameter)
{
  Serial.println("Monitor Task started on Core " + String(xPortGetCoreID()));

  for (;;)
  {
    sysMonitor.printStatus();
    vTaskDelay(10000 / portTICK_PERIOD_MS); // 系统状态代码
  }
}
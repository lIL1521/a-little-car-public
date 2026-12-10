#include "connect.h"
#include "system.h"
#include "drivers.h"
#include "driver/gpio.h"
#include "io.h"
#include "hspi.h"
#include "esp_coexist.h"

TaskHandle_t hTaskMonitor = nullptr;

void connect_setup()
{
  // ap_setup(); //这是wifiAP启动代码+1
  //  xTaskCreatePinnedToCore([](void* p){ native_wifi_ap_init(); vTaskDelete(NULL); }, "WiFiInit", 4096, NULL, 2, NULL, 1); //wifi-AP设定
  // [旧] wifi_setup(); // wifi-STA设定（已迁移至 wifi1_setup）
  wifi1_setup(); // [新] 事件驱动 WiFi 连接（wifi_connect_1.cpp）
  Serial.println("=== Wifi Setup Complete ===");
  delay(1500);
  ser_mdns_init(); // mDNS 管理任务（等待 g_networkStatus==1 后自动启动）
  mdns_gr_init();  // mDNS 传感器组域名广播（等待 g_networkStatus==1 后自动启动）
  pair_nvs_init();
  // bluetooth_setup();
  xTaskCreatePinnedToCore([](void *p)
                          { bluetooth_setup();vTaskDelete(NULL); }, "BLuetoothInit", 4096, NULL, 1, NULL, 1); // 蓝牙部分设定
  startTimeSyncBackground();
  Serial.println("=== Bluetooth Setup Complete ===");
  mdns_access_start();
}

void driver_setup()
{
#if START_SCREEN_MODE
  initDisplay(); // 屏幕显示问题，疑似端口虚接
#endif
  startBreathTask();
}

void system_setup()
{
  xTaskCreatePinnedToCore(MonitorTask, "Monitor", 4096, NULL, 2, &hTaskMonitor, 1);
  // startVoltageMonitor();  //电压监测，但是当前无效
  startTimeSyncBackground();
  // 开机自动初始化 STM32 串口链路（函数内部已做一次性保护）
  io_hardware_init_stm32();
  app_main1_stm32();
  esp_coex_preference_set(ESP_COEX_PREFER_WIFI);

  // 初始化 HSPI 从机（与 STM32 的高速 SPI 通信通道）
  esp_err_t hspi_ret = hspi_slave_init();
  if (hspi_ret == ESP_OK)
  {
    Serial.println("[HSPI] HSPI Slave initialized successfully.");
  }
  else
  {
    Serial.printf("[HSPI] HSPI Slave init failed: %s\n", esp_err_to_name(hspi_ret));
  }
  // soc_i2c(); //硬件检测子函数
  mqtt_cmd_init();
}

// SPI 测试自动触发：UART 链路建立后发送 "spo" 激活 STM32，双方同步启动
static void spi_auto_trigger(void)
{
#if HSPI_TEST_ENABLE
  static bool s_spo_sent = false;
  if (s_spo_sent)
    return;
  if (!Uart_Connected_Flag)
    return; // 等 UART 链路确认
  s_spo_sent = true;
  Serial.println("[CMD] Auto-trigger: sending CMD_SPI_TEST 'spo' to STM32...");
  io_SendPacket_Min(CMD_SPI_TEST, (const uint8_t *)"spo", 3);
  Serial.println("[CMD] Waiting 2s for STM32 to prepare SPI...");
  delay(2000);
  spi_test_start();
#else
  (void)0;
#endif
}

void setup()
{
  Serial.begin(115200);
  driver_setup();
  connect_setup();
  system_setup();
  Serial.println("=== System Started ===");
  Serial.println("Setup Complete. Loop running on Core " + String(xPortGetCoreID()));
}

void loop()
{
#if START_SCREEN_MODE
  screen_refresh();
#endif
  io_HeartbeatLoopProbe();
// io_test_usart1_start_raw_monitor(); // 启动 UART2 原始数据监视器 (仅调试用)
#if HSPI_TEST_ENABLE
  spi_auto_trigger();
#endif
  // fpu_test(); // 浮点运算性能测试
  // delay(1000);
}
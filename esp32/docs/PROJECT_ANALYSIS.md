# ESP32 多功能物联网终端 — 项目全量分析报告

## 0. 文档信息

| 项目 | 内容 |
|------|------|
| 芯片平台 | ESP32 (Xtensa LX6 双核) |
| 框架 | PlatformIO + Arduino 框架 (ESP-IDF 底层) |
| 开发语言 | C/C++ (混合) |
| 屏幕 | SSD1306 OLED 128×64, I²C 地址 0x3C |
| 板载 LED | GPIO2 (PWM LEDC 呼吸灯) |
| 与 STM32 通信 | UART2 (TX=GPIO17, RX=GPIO16) + 握手信号 GPIO4/GPIO5 |
| 分区配置 | `huge_app.csv` (大应用分区) |
| 调试串口 | UART0, 115200 baud |

---

## 1. 整体架构图

```mermaid
flowchart TD
    MAIN["main.cpp<br/>setup: driver_setup → connect_setup → system_setup<br/>loop: screen_refresh → io_HeartbeatLoopProbe → spi_auto_trigger"]

    MAIN --> CONNECT["connect · 连接层<br/>WiFi STA / BLE 蓝牙 / 指令解析<br/>AP 模式 / 配网修复 / MQTT 监听<br/>mDNS 广播 / mDNS 访问"]
    MAIN --> DRIVERS["drivers · 驱动层<br/>OLED 显示 / LED 呼吸灯<br/>硬件检测 / 3D 渲染"]
    MAIN --> SYSTEM["system · 系统层<br/>系统监控 / 时间同步 (NTP/UART)<br/>NVS 持久化 / 电压监测 / 运动控制"]
    MAIN --> SENSORS["sensors · 传感器层<br/>iPhone UDP / 配对 (cTW8/9)<br/>mDNS 广播 / mDNS 发现 / FPU 测试"]

    SYSTEM --> IO["io · 串口 + SPI 层<br/>UART 驱动 / 帧协议栈 / 状态机解析<br/>心跳保活 / 时间同步<br/>HSPI 主从切换 (hspi_tran) / 传感器 SPI (hspi_send)"]

    IO --> STM32_UART["STM32 · UART 下位机"]
    IO --> STM32_HSPI["STM32 · HSPI 高速通道"]
    IO --> IPHONE["iPhone · UDP 推流"]
```

> 纯文本环境下可用：`main.cpp → (connect | drivers | system | sensors) → io → (STM32 UART | STM32 HSPI | iPhone UDP)`

---

## 2. 引脚定义总表

| 引脚号 | 功能 | 方向 | 用途 | 所属模块 |
|--------|------|------|------|---------|
| GPIO2 | LED_PWM | 输出 | 板载 LED 呼吸灯 (PWM LEDC CH0) | led_pwm_blink |
| GPIO4 | TX_SIGNAL_PIN | 输出 | UART 发送握手信号 | io |
| GPIO5 | RX_SIGNAL_PIN | 输入 | UART 接收握手信号，内部下拉 | io |
| GPIO12 | HSPI_MISO_PIN | — | HSPI 主机输入/从机输出 | hspi |
| GPIO13 | HSPI_MOSI_PIN | — | HSPI 主机输出/从机输入 | hspi |
| GPIO14 | HSPI_SCLK_PIN | — | HSPI 时钟 | hspi |
| GPIO15 | HSPI_CS_PIN | — | HSPI 片选 | hspi |
| GPIO16 | RX_DATA_PIN_STM32 | 输入 | UART2 RX，接收 STM32 数据 | io |
| GPIO17 | TX_DATA_PIN_STM32 | 输出 | UART2 TX，发送数据到 STM32 | io |
| GPIO21 | SDA | I²C | OLED 屏幕数据线 (I²C 默认) | screendisplay |
| GPIO22 | SCL | I²C | OLED 屏幕时钟线 (I²C 默认) | screendisplay |
| GPIO34 | ADC1_CHANNEL_6 | 输入 | 电压监测 ADC（当前未启用） | votlage_monitor |
| (旧) GPIO26 | (TX_DATA_PIN_STM32_OLD) | — | 已被注释，替换为 GPIO17 | — |
| (旧) GPIO27 | (RX_DATA_PIN_STM32_OLD) | — | 已被注释，替换为 GPIO16 | — |

---

## 3. 变量清单与说明

### 3.1 全局状态变量

| 变量名 | 类型 | 初始值 | 作用域 | 用途 |
|--------|------|--------|--------|------|
| `hTaskMonitor` | `TaskHandle_t` | `nullptr` | `main.cpp` | Monitor 任务句柄 |
| `g_networkStatus` | `int` | `0` | 全局 | WiFi 网络状态: 0=未验证, 1=正常, -1=断开 |
| `wifi_forced_off` | `volatile bool` | `false` | 全局 | WiFi 强制关闭标志 (蓝牙可控制) |
| `connect_requested` | `volatile bool` | `false` | 全局 | WiFi 连接请求标志 |
| `ever_connected` | `volatile bool` | `false` | 全局 | 是否曾成功连接过 WiFi |
| `off_logged` | `volatile bool` | `false` | 全局 | WiFi 关闭日志是否已打印 |
| `g_ble_connected` | `volatile bool` | `false` | bluetooth_se.cpp | BLE 客户端是否已连接 |
| `g_ble_ready` | `volatile bool` | `false` | bluetooth_se.cpp | BLE 广播是否已启动 |
| `g_timeSynced` | `bool` | `false` | time.cpp | 系统时间是否已同步成功 |
| `g_ntpConfigured` | `bool` | `false` | time.cpp | NTP UDP 客户端是否已配置 |
| `g_failCount` | `int` | `0` | time.cpp | NTP 请求连续失败次数 |
| `g_lastAttemptMs` | `uint32_t` | `0` | time.cpp | 上次 NTP 请求时间戳 |
| `g_timezoneConfigured` | `bool` | `false` | time.cpp | 时区是否已配置 (CST-8) |
| `Uart_Connected_Flag` | `volatile uint8_t` | `0` | 全局 | UART 链路连接标志 |
| `g_last_rx_tick` | `volatile uint32_t` | `0` | 全局 | 上次 UART 接收数据的时间 (ms) |
| `g_rx_packet` | `Protocol_Packet_t` | `{0}` | 全局 | 当前接收到的协议包 |
| `shared_data` | `SharedData_t` | `{}` | 全局 | UART 收发共享数据缓冲区 |
| `breathTaskHandle` | `TaskHandle_t` | `nullptr` | led_pwm_blink.cpp | 呼吸灯任务句柄 |
| `g_timeSyncTaskHandle` | `TaskHandle_t` | `NULL` | time.cpp | 时间同步任务句柄 |
| `g_serverName` | `char[64]` | `{0}` | pair_mode.cpp | HTTP 服务器地址（配网第 2 步保存） |
| `g_serverPort` | `uint16_t` | `0` | pair_mode.cpp | HTTP 服务器端口 |
| `g_mqtt_client_id` | `char[32]` | `{0}` | pair_mode.cpp | MQTT 客户端 ID |
| `g_mqtt_password` | `char[64]` | `{0}` | pair_mode.cpp | MQTT 密码 |
| `g_mqtt_broker` | `char[64]` | `{0}` | pair_mode.cpp | MQTT Broker URL |
| `s_io_hw_inited_stm32` | `static bool` | `false` | io_send_usart1.c | STM32 UART 硬件是否已初始化 |
| `s_io_stack_started_stm32` | `static bool` | `false` | io_send_usart1.c | STM32 协议栈是否已启动 |
| `io_send_mutex` | `SemaphoreHandle_t` | `NULL` | 全局 | UART 发送互斥锁 |
| `g_netTaskHandle` | `TaskHandle_t` | `NULL` | `pair_mode.cpp` | 网络操作任务句柄（cTW5/cTW7 互斥） |
| `g_netTaskSuperseded` | `volatile bool` | `false` | `pair_mode.cpp` | 新任务到达时置 true，旧任务检测后自行退出 |
| `g_mdns_initialized` | `volatile bool` | `false` | `ser_mdns.cpp` (声明于 `system.h`) | mDNS 是否已初始化（ser_mdns 与 mdns_gr 并发保护） |
| `s_mdns_access_handle` | `static TaskHandle_t` | `NULL` | `give_ip.cpp` | MdnsAccess 任务句柄 |
| `s_mdns_access_stop` | `static volatile bool` | `false` | `give_ip.cpp` | MdnsAccess 停止请求标志 |

### 3.2 WiFi 内部静态变量（旧版 `wifi_connect.cpp`，主入口已不使用）

> ⚠️ 下列变量全部位于**旧版** `src/modules/connect/wifi_connect.cpp`；其入口 `wifi_setup()` 已在 `main.cpp` 中注释掉，仅保留兼容。
> 当前主入口 `wifi1_task()` 使用的是 `g_wifi1_state` / `g_wifi1_retry_count`（最多 3 次事件重连）/ `g_wifi1_reconnect_pending` / `g_wifi1_handlers_registered`（见 §6.1.1）。

| 变量名 | 类型 | 用途 |
|--------|------|------|
| `disconnect_start_ms` | `static uint32_t` | 记录 WiFi 断开起始时间，用于超时判断 |
| `check_start_ms` | `static uint32_t` | 初始网络检测起始时间 |
| `initial_check_count` | `static int` | 初始网络检测计数 (最多3次) |
| `last_retry_ms` | `static uint32_t` | 后台重试上次时间戳 |
| `background_retry_count` | `static int` | 后台重试计数 (最多3次) |

### 3.3 时间同步状态变量

| 变量名 | 类型 | 用途 |
|--------|------|------|
| `g_waitingOfflineTs` | `static bool` | 是否正在等待离线模式 STM32 时间戳 |
| `g_waitingOnlineTs` | `static bool` | 是否正在等待在线模式 STM32 时间戳 |
| `g_waitReqStartMs` | `static uint32_t` | 时间同步请求发送时间 |
| `g_prevWifiConnected` | `static bool` | 上一次 WiFi 连接状态 |
| `g_onlineSyncTriggered` | `static bool` | 在线校准是否已触发 |
| `g_offlineCheckTriggered` | `static bool` | 离线校准是否已触发 |
| `g_lastReqAttemptMs` | `static uint32_t` | 上次时间请求发送时间 |

### 3.4 BLE 接收状态静态变量

| 变量名 | 类型 | 用途 |
|--------|------|------|
| `rxBuffer` | `static uint8_t[MAX_DATA_SIZE]` | BLE 分包接收缓冲区（**20KB**，`onWrite` 内 `MAX_DATA_SIZE = 20*1024`；文件作用域的 `MAX_DATA_SIZE = 80*1024` 被局部常量遮蔽，实际未使用） |
| `rxBufferLen` | `static size_t` | 当前已接收字节数 |
| `isDiscarding` | `static bool` | 是否正在丢弃当前包 (安全保护) |
| `lastValidLogTime` | `static unsigned long` | 上次有效日志时间 (限频3s) |
| `lastErrorLogTime` | `static unsigned long` | 上次错误日志时间 (限频5s) |

---

## 4. 命令定义总表

### 4.1 UART 串口协议命令 (与 STM32 交互)

| 宏名称 | 命令值 | 方向 | 用途 |
|--------|--------|------|------|
| `CMD_HEARTBEAT` | **0x01** | 双向 | 心跳保活包，ACK 负载为 `0x00 0x00` |
| `CMD_TIME_REQ` | **0x20** | ESP32→STM32 | 时间同步请求，负载 1 字节: `0x01`(在线) / `0x02`(离线) |
| `CMD_TIME_DATA` | **0x21** | 双向 | 时间同步数据，负载格式 `T:UnixTimestamp` |
| `CMD_MOVE` | **0x22** | ESP32→STM32 | 运动控制指令，负载 4 个 float: `speed`, `speed_x`, `speed_y`, `steering` (共 16 字节) |
| `CMD_RESET` | **0xFF** | ESP32→STM32 | 复位指令，通知 STM32 复位 |
| `CMD_SPI_TEST` | **0x30** | ESP32→STM32 | SPI 自动触发/联调指令，payload 为 `spo`；收到后按 `HSPI_TEST_ENABLE` 调用 `spi_test_start()` |

**屏幕刷新控制宏**:
| 宏名称 | 默认值 | 用途 |
|--------|--------|------|
| `START_SCREEN_MODE` | **0**（`include/drivers.h`） | 启用/禁用 OLED 屏幕显示功能（`main.cpp` 中通过 `#if START_SCREEN_MODE` 控制，当前为禁用，非注释代码） |
| `HSPI_TEST_ENABLE` | **0**（`include/hspi.h`） | 启用/禁用 SPI 联调自动触发与 `spi_test` 任务 |
| `SENSOR_SHARE_DEBUG` | **0**（`include/iphone_sensor.h`） | 传感器共享链路调试日志；置 1 才创建 `mdns_gr_log` 任务 |

**UART 帧格式**:
```
┌─────────┬─────────┬──────┬──────┬──────────────┬──────────┐
│  0xAA   │  0x55   │ LEN  │ CMD  │   PAYLOAD    │ CHECKSUM │
│ 帧头1   │ 帧头2   │长度  │命令  │ 最多59字节   │累加和取低8位│
└─────────┴─────────┴──────┴──────┴──────────────┴──────────┘
```
- **LEN** = CMD(1) + PAYLOAD(n) 字节数
- **CHECKSUM** = LEN + CMD + PAYLOAD 各字节累加和 & 0xFF
- **PAYLOAD 最大长度**: `TX_BUFFER_SIZE - 5 = 59` 字节

### 4.2 BLE 蓝牙控制指令

所有指令以 `cT` (字节 `0x63 0x54`) 为前缀。

#### 4.2.1 WiFi 控制指令 (`cTWx`)

| 指令       | ASCII         | 功能         | 详细行为                                                                                  |
| -------- | ------------- | ---------- | ------------------------------------------------------------------------------------- |
| **cTW1** | `63 54 57 31` | 开启/唤醒 WiFi | 调用 `wifi1_wake()`：清 `wifi_forced_off`、重置重试计数、`WIFI1_FORCED_OFF→WIFI1_IDLE` 后 `wifi1_connect()` |
| **cTW2** | `63 54 57 32` | 重启 WiFi    | 调用 `wifi1_restart()`，重置状态/重试计数并重新 `WiFi.mode(WIFI_STA)` + 连接 |
| **cTW3** | `63 54 57 33` | 关闭 WiFi    | 调用 `wifi1_force_off()`：先 `mqtt_cmd_disconnect()` → `ntp_stop_udp()` → `WiFi.disconnect(true,true)` + `WIFI_OFF`，置 `WIFI1_FORCED_OFF`/`wifi_forced_off=true`（已关闭则仅日志） |
| **cTW4** | `63 54 57 34-` | WiFi 配网 + 服务器信息 | 两步配网：`cTW4-{"ssid":"...","password":"..."}` 配 WiFi；2 分钟内发送 `{"servername":"...","port":...}` 保存 HTTP 服务器地址 |
| **cTW5** | `63 54 57 35-` | 获取/验证 MQTT 凭证 | 两个子模式：① `cTW5-{"account":"...","totp":"..."}`（或 CSV 格式 `cTW5-admin,849063`）获取凭证 ② `cTW5-{"mqtt_server":"...","mqtt_port":...}` 验证 MQTT 连通性 |
| **cTW7** | `63 54 57 37-` | 直连 WiFi 修复 | `cTW7-{"ssid":"...","password":"..."}` 覆盖保存 WiFi 凭证，切断旧 WiFi 连接后重连（最长 15s），成功后启动 MQTT 指令监听；与 cTW5 任务互斥 (`g_netTaskHandle`) |

#### 4.2.2 IO 控制指令 (`cTIx`)

| 指令       | ASCII         | 功能              | 详细行为                                                |
| -------- | ------------- | --------------- | --------------------------------------------------- |
| **cTI1** | `63 54 49 31` | 开启 IO 测试        | ⚠️ **已禁用** — 避免与 STM32 链路争用 UART 端口                 |
| **cTI2** | `63 54 49 32` | 初始化/启动 STM32 链路 | 调用 `io_hardware_init_stm32()` + `app_main1_stm32()` |
| **cTI3** | `63 54 49 33` | 复位 STM32        | 发送 `CMD_RESET(0xFF)`，延时 300ms 后通过 UART 下发当前时间戳      |

#### 4.2.3 传感器配对指令 (`cTW8` / `cTW9`)

| 指令 | ASCII | 功能 | 详细行为 |
|------|-------|------|---------|
| **cTW8** | `63 54 57 38` | iPhone 传感器配对启动 | 调用 `iphone_sensor_pair_handle_ctw8()`，激活 3 分钟配对窗口 |
| **cTW9** | `63 54 57 39-` | iPhone 传感器配置下发 | `cTW9-{"ip":"192.168.x.x","port":5678}`，在校验 cTW8 窗口内保存传感器服务器 IP/端口到 NVS |

**配对流程**：
```
cTW8 ─→ 开启 3 分钟配对窗口
cTW9 ─→ 校验窗口是否激活 + 是否超时 3min
       ├─ 有效 → 解析 JSON → 写入 NVS (iphone_sensor 命名空间) → 回复 cTW-received
       └─ 无效 → 静默丢弃
```

#### 4.2.4 mDNS 访问控制指令 (`cTAx`)

| 指令 | ASCII | 功能 | 详细行为 |
|------|-------|------|---------|
| **cTA1** | `63 54 41 31` | 重启 MdnsAccess | 调用 `mdns_access_restart()`，重新执行 mDNS 解析 → HTTP GET `/search` |

---

## 5. FreeRTOS 任务详细分析

### 5.1 任务总览 (19 个任务定义，另有若干条件创建)

| # | 任务名称 | 入口函数 | CPU 核心 | 优先级 | 栈大小 | 类型 | 说明 |
|---|---------|---------|---------|--------|--------|------|------|
| 1 | `WiFi1Task` | `wifi1_task()` | Core 0 | 3 | **4096** | 永久循环 | 事件驱动 WiFi 连接/断线重连 + 兼容轮询（500ms 周期，`wifi_connect_1.cpp`） |
| 2 | `PairTask` | Lambda `[]{ ... }` | Core 1 | 1 | 4096 | 永久循环 | cTW4 两步配网队列处理（首次 `pair_parse_async()` 时创建） |
| 3 | `cTW5_Task` | Lambda `[]{ ... }` | Core 1 | 1 | 4096 | **一次性** | HTTP POST + MQTT 测试，执行后自删除 |
| 4 | `BLuetoothInit` | Lambda `[]{ bluetooth_setup(); }` | Core 1 | 1 | 4096 | **一次性** | BLE 初始化后自删除 |
| 5 | `BreathLED` | `BreathTask()` | Core **0** | 1 | 4096 | 永久循环 | 呼吸灯 PWM 控制 |
| 6 | `Monitor` | `MonitorTask()` | Core 1 | 2 | 4096 | 永久循环 | 系统监控 (内存) |
| 7 | `TimeSync` | `TimeSyncTask()` | Core 1 | **3** | 4096 | 永久循环 | NTP + UART 时间同步 |
| 8 | `UART_Link_Monitor` | `Task_UartLinkMonitor()` | 未绑定 | IDLE+3 | **2048** | 永久循环 | UART 数据接收与链路监控（`xTaskCreate` 无绑定） |
| 9 | `IO_Loop_Task` | `io_task_runner()` | 未绑定 | IDLE+1 | 4096 | **可选测试** | 仅在 `ENABLE_STM32_STARTUP_TEST=1` 时创建，默认关闭；`xTaskCreate` 无绑定 |
| 10 | `SensorPair` | `iphone_sensor_pair_task()` | Core 1 | 1 | 3072 | 永久循环 | iPhone 传感器配对（队列驱动，cTW8/cTW9） |
| 11 | `hspi_slave_task` | `hspi_slave_task()` | Core **0** | 5 | 4096 | 永久循环 | HSPI 主从切换与双向传输；连续超时后重建驱动，外部可通过 `hspi_slave_request_recovery()` 触发恢复 |
| 12 | `mdns_task` | `mdns_manager_task()` | 未绑定 | 5 | 4096 | 永久循环 | mDNS 服务广播 `_littlecar._tcp`（`xTaskCreate` 无绑定） |
| 13 | `mdns_gr_task` | `mdns_gr_task()` | 未绑定 | 5 | 4096 | 永久循环 | mDNS 传感器组广播 `_littlecar-sensor._tcp`（`xTaskCreate` 无绑定） |
| 14 | `MoveCtrlTask` | `move_control_task()` | Core **0** | 1 | **2048** | 永久循环 | 运动控制指令队列出队、限频 (50Hz)、UART 发送（`CMD_MOVE`） |
| 15 | `MdnsAccess` | `mdns_access_task()` | Core 1 | 1 | 4096 | **一次性** | mDNS 主机名解析 → HTTP GET `/search`；成功后自删除 |
| 16 | `iPhoneSensor` | `iphone_sensor_task()` | 未绑定 | 1 | 3072 | 永久循环 | iPhone 传感器 UDP 数据接收（`xTaskCreate` 无绑定，由 `iphone_sensor_start()` 创建） |
| 17 | `cTW7_Task` | `repair_cTW7_task()` | Core 1 | 1 | **3072** | **一次性** | cTW7 直连 WiFi 修复 + 条件化启动 MQTT 监听（`repair_mode.cpp`，自删除） |
| 18 | `mdns_gr_udp` | `mdns_gr_udp_task()` | 未绑定 | 5 | 4096 | 永久循环 | UDP 61913 原生 socket 接收 SensorStream 84B 包 → `iphone_sensor_share_feed()`（另一条传感器数据入口，`mdns_gr_init()` 创建） |
| 19 | `MqttSensor` | `mqtt_sensor_report_task()` | Core 1 | 1 | 4096 | 永久循环 | iPhone 传感器 84B 原始包 → JSON 上报 `esp32/{mac}/sensors`，1s 心跳帧（`mqtt_cmd_init()` 中创建） |

> **条件创建（默认配置下不存在）**: `IO_Loop_Task`（`ENABLE_STM32_STARTUP_TEST=1`）、`spi_test`（`HSPI_TEST_ENABLE=1`，3072/优先级3/无绑定）、`mdns_gr_log`（`SENSOR_SHARE_DEBUG=1`，4096/优先级3/无绑定）、电压监测任务（`startVoltageMonitor()` 已注释）、UART2 原始监视器（`loop()` 中已注释）、旧版 `WiFiTask`（`wifi_setup()` 已注释）。
> **说明**: MQTT 指令监听已从应用层 `MqttCmdTask` (PubSubClient + 手动状态机) 迁移为 **ESP-MQTT** (`esp_mqtt_client`) 原生驱动。ESP-MQTT 库内部自行管理 TCP 连接、keepalive、自动重连和任务调度，不再需要应用层专用保活任务；但保留了独立的传感器上报任务 `MqttSensor`。
> **补充**: `spi_auto_trigger()` 不是独立任务，它在 UART 链路建立后发送 `CMD_SPI_TEST(0x30)`，等待 2s 后调用 `spi_test_start()` 创建 `spi_test` 任务；收到 STM32 回发的 `CMD_SPI_TEST` 时（`id_received_usart1.c`）也会 `spi_test_start()`（两者均受 `HSPI_TEST_ENABLE` 控制）。

### 5.2 任务详细行为

#### 5.2.1 WiFi1Task / wifi1_task (Core 0, 优先级 3, 栈 4096, 轮询 500ms)
```
启动: wifi1_register_handlers() 注册 3 个 esp_event 处理器
      pair_wifi_nvs_load() → 优先从 NVS 加载凭证 → wifi1_connect()
┌──────────────────────────────────────────┐
│ 0) wifi_forced_off == true (cTW3/cTW7 接管)
│    → 切 WIFI1_FORCED_OFF, 让行, 500ms 后继续
│ 0.1) FORCED_OFF → 恢复: 清零重试计数
│    ├─ WiFi 已连 → 同步状态 + notifyNetworkUp()
│    │              + mqtt_cmd_init() 恢复监听
│    └─ 未连 → 回到 IDLE, wifi1_connect()
│ 1) g_wifi1_reconnect_pending → wifi1_connect()   ← 断线事件驱动
│ 2) connect_requested (兼容层) → wifi1_connect()
│ vTaskDelay(500ms) ─────────────────────→ │
└──────────────────────────────────────────┘
事件回调 (esp_event):
  STA_CONNECTED    → WIFI1_CONNECTING_IP, g_networkStatus=0
  IP_STA_GOT_IP    → WIFI1_CONNECTED, g_networkStatus=1,
                     ever_connected=true, notifyNetworkUp(), mqtt_cmd_init()
  STA_DISCONNECTED → WIFI1_IDLE, g_networkStatus=-1,
                     重试计数+1 (≤3 时置 reconnect_pending, 否则停止重连)
                     漫游 (WIFI_REASON_ROAMING) 不改变状态
```
> **注意**: 旧版轮询状态机 `WIFI_STATE_IDLE/CONNECTING`、10 秒初始互联网检测（`www.msftconnecttest.com:80`）、后台 60s×3 次重试均属于 `wifi_connect.cpp`（`wifi_setup()` 已注释，未参与运行），见 §6.1.1。

#### 5.2.2 PairTask (Core 1, 优先级 1, 栈 4096)
```
启动时创建 (首次调用 pair_parse_async)
队列等待 xQueueReceive(g_pairQueue, portMAX_DELAY)
  ↓ 收到 JSON
  ├─ 含 ssid/password → 第1步配网
  │  → strlcpy(ssid, password) → wifi1_restart()
  │  → g_pairState = PAIR_WIFI_DONE (120s 超时)
  ├─ 含 servername/port → 第2步配网 (需 PAIR_WIFI_DONE 状态)
  │  → 保存 g_serverName/g_serverPort
  │  → BLE 回复 cTW-received
  └─ 其他 → 忽略
```

#### 5.2.3 cTW5_Task (Core 1, 优先级 1, 栈 4096)
```
一次性任务，由 pair_send_to_server_async() 创建
  ↓
解析 payload (JSON 或 CSV):
├─ {"account","totp"} (或 CSV: admin,849063) → 凭证模式
│  → HTTP POST /api/pair → 获取 MQTT 凭证
│  → MQTT 连接测试 (PubSubClient)
│  → 成功 → BLE 回复 cTW-received
│  → 启动 MQTT 指令监听 (mqtt_cmd_init)
└─ {"mqtt_server","mqtt_port"} → 验证模式
   → 直接 MQTT 连接测试 (跳过 HTTP)
   → 成功 → BLE 回复 cTW-received
  ↓
vTaskDelete(NULL) 自删除
```

##### 5.2.4 mdns_task / mdns_gr_task (优先级 5, 栈 4096)

**功能**: 双模块 mDNS 广播架构，管理各自的生命周期和网口绑定。

**mdns_task** (`ser_mdns.cpp`): 监听网络状态，启动 mDNS 并注册 `_littlecar._tcp` 服务。
- 使用 `is_network_ready()` 双保险检测（`g_networkStatus == 1` 或 `WiFi.status() == WL_CONNECTED`）
- 断网时调用 `stop_mdns_service()` 完整释放 mDNS 资源（非仅禁用 IP4）
- 每次 `mdns_init()` 后显式绑定 WiFi STA 网口并发送 IPv4 公告

**mdns_gr_task** (`mdns_gr.cpp`): 广播传感器组域名 `_littlecar-sensor._tcp`。
- 通过 `g_mdns_initialized` 检测 ser_mdns 是否已 init，复用其 mDNS 上下文
- 自行 init 时同样调用 `mdns_gr_attach_netif()` 绑定网口
- 断网时重置网口绑定状态，重连后重新绑定

**mDNS 配置**:
| 参数 | 值 |
|------|-----|
| 主机名 | `littlecar` |
| 实例名 | `Little Car Server` |
| 服务类型 | `_littlecar._tcp` |
| 端口 | 9963 |
| 传感器组服务类型 | `_littlecar-sensor._tcp` |

**集成位置**: `connect_setup()` 中依次调用 `ser_mdns_init()`（→ `mdns_task`）→ `mdns_gr_init()`（→ `mdns_gr_task` + `mdns_gr_udp`，共 3 个任务）。

##### 5.2.5 MoveCtrlTask (Core 0, 优先级 1, 栈 2048)

**功能**: 运动控制指令出队、50Hz 限频、通过 UART `CMD_MOVE` 发送到 STM32。

**控制流**:
```
队列等待 xQueueReceive(s_move_queue, 100ms 超时):
  ↓ 收到 MoveCmd_t
  ├─ 限频检查: 距上次发送 < 20ms → 丢弃（50Hz 上限）
  ├─ UART 连接检查: Uart_Connected_Flag == 0 → 丢弃
  └─ 打包 4 个 float (16 字节) → 互斥发送 io_SendPacket_Min(CMD_MOVE)
     └─ s_last_move_ms = now
```

**集成位置**: 由 `move_control_send()` 首次调用时触发 `move_control_init()` 懒创建。

##### 5.2.6 BreathLED (Core 0, 优先级 1, 栈 4096)
```
循环: duty = 0→255 递增, 255→0 递减, 步进=2, 每10ms一次
周期 ≈ (255/2 + 255/2) × 10ms ≈ 2.55 秒
```

#### 5.2.7 TimeSync (Core 1, 优先级 3, 栈 4096)
```
每 100ms 执行 syncTimeIfNeeded():
├─ NTP 请求 (WiFi 连接时)
│  ├─ 指数退避: 5s×2^failCount, failCount>4 固定60s (上限 60s)
│  ├─ 服务器: ntp.aliyun.com / ntp1.aliyun.com (超时轮换), UDP:123, 本地端口 6603
│  └─ 响应超时: 2000ms, 最大失败15次
├─ 网络状态切换检测 (联网↔断网重置单次触发标志)
├─ 在线校准: 连网后触发1次
│  └─ UART 请求 STM32 时间戳 → 相差≥1s → 下发 NTP 时间
└─ 离线校准: 断网后触发1次
   └─ UART 请求 STM32 时间戳 → 本地无效或相差≥1s → 采用 STM32 时间
```

#### 5.2.8 UART_Link_Monitor (优先级 IDLE+3, 栈 2048)
```
每 10ms:
├─ io_ProcessRxData() — 读取 UART 缓冲、解析协议帧
│  ├─ 心跳 (0x01): 应答 ACK, 记录间隔
│  ├─ 时间请求 (0x20): 回复时间戳
│  └─ 时间数据 (0x21): 解析并设置系统时间
└─ io_UpdateUartLinkState() — 超时 3s 则断连
```

---

## 6. 各模块功能详解

### 6.1 connect 模块 — 连接管理

#### 6.1.1 WiFi STA 连接 (`wifi_connect_1.cpp`)

**功能说明**: 当前主入口的 WiFi 管理，**事件驱动**（`esp_event` 处理器）+ 500ms 兼容轮询，内部状态机 `wifi1_state_t`，断线重连依赖 ESP-IDF 事件与自动重连。

**内部状态枚举**: `WIFI1_IDLE` → `WIFI1_CONNECTING_AP` → `WIFI1_CONNECTING_IP` → `WIFI1_CONNECTED`，以及 `WIFI1_FORCED_OFF`（cTW3/cTW7 外部接管）。

**核心接口**:
- `wifi1_setup()` 创建 `WiFi1Task`，固定 Core 0，栈 4096，优先级 3
- `wifi1_task()` 入口：注册事件处理器 → `pair_wifi_nvs_load()`（优先 NVS 凭证）→ 首次 `wifi1_connect()`，之后 500ms 轮询兼容全局变量
- `wifi1_connect()` 非阻塞 `WiFi.mode(WIFI_STA)` + `WiFi.begin()`，状态转 `CONNECTING_AP`
- `wifi1_wake()` / `wifi1_restart()` / `wifi1_set_credentials()` 重置重试计数并重新发起连接
- `wifi1_disconnect()` 会先 `mqtt_cmd_disconnect()` 和 `ntp_stop_udp()`，再 `WiFi.disconnect(true,true)` + `WIFI_OFF`
- `wifi1_force_off()` (cTW3) = `wifi1_disconnect()` + 置 `WIFI1_FORCED_OFF` + `wifi_forced_off=true`
- `wifi1_get_network_status()` 返回 `g_networkStatus`

**事件回调**:
```
WIFI_EVENT_STA_CONNECTED     → WIFI1_CONNECTING_IP, g_networkStatus=0, off_logged=false
IP_EVENT_STA_GOT_IP          → WIFI1_CONNECTED, g_networkStatus=1, ever_connected=true,
                                清重试计数 → notifyNetworkUp() → mqtt_cmd_init() (恢复监听)
WIFI_EVENT_STA_DISCONNECTED  → WIFI1_IDLE, g_networkStatus=-1；
                                reason==WIFI_REASON_ROAMING 时忽略；
                                重试计数 +1，≤3 时置 g_wifi1_reconnect_pending，否则停止重连
```

**轮询主循环（每 500ms）**:
```
1) wifi_forced_off → 切 WIFI1_FORCED_OFF，让出控制权（不改 g_networkStatus）
2) 从 FORCED_OFF 恢复 → 清重试计数；WiFi 已连则同步状态 + notifyNetworkUp() + mqtt_cmd_init()
3) g_wifi1_reconnect_pending → wifi1_connect()
4) connect_requested（兼容层，由旧 API 写入）→ wifi1_connect()
```

**兼容与废弃说明**: 旧版 `wifi_connect.cpp`（`wifi_service()`/`wifi_monitor()`：10 秒 3 次互联网检测 `www.msftconnecttest.com:80` + 后台 60s×3 次重试 + 断开超 10s 自动关机）**未被调用**，仅保留源码；`g_networkStatus` 的 0/1/-1 语义仍由 wifi1 事件回调维护。

**跨核说明**: WiFi API 主要发生在 Core 0 的事件/任务上下文，但 `wifi1_wake()`/`wifi1_force_off()`/`wifi1_restart()` 也会被 BLE 回调任务（Core 1）直接调用；模块靠“状态复位 + 事件回调权威”保证一致，而非完全单核串行。

#### 6.1.2 AP 模式 (`ap_mode.cpp`)

**功能说明**: 使用 ESP-IDF 原生 API 创建 WiFi 热点，当前已暂停维护 (`main.cpp` 中已注释)。

**配置**:
- SSID: `ESP32_AP`, 密码: `12345678fbbbvssp`
- 通道: 7, 最大连接: 4, 认证: WPA2_PSK
- 默认 IP: 192.168.4.1/24

#### 6.1.3 BLE 蓝牙 (`bluetooth_se.cpp`)

**功能说明**: 基于 NimBLE 库实现低功耗蓝牙 BLE 服务端，提供无线指令收发通道。

**BLE 配置参数**:
| 参数 | 值 |
|------|-----|
| 设备名 | `ESP32_BLE_Device` |
| 服务 UUID | `12345678-1234-5678-1234-56789abcdef0` |
| 特征 UUID | `abcdef01-1234-5678-1234-56789abcdef0` |
| 特征属性 | READ + WRITE + NOTIFY |
| 最大接收数据 | 20KB/包 |
| MTU | 动态协商（ATT_MTU - 3），默认 23 字节 |

**BLE 接收上限实现**: `MAX_DATA_SIZE = 20 * 1024`（20KB，定义在 `bluetooth_se.cpp` 的 `onWrite` 回调局部静态变量中），超过后直接丢弃，防止 BLE 分包缓冲区溢出。


**数据接收机制**:
- 包头检测: 前 2 字节 `0x63 0x54` (ASCII "cT") 为合法指令前缀
- 单包 (长度 < MTU=20): 直接调用 `processReceivedData1()` 处理
- 多包 (长度 == MTU): 等待后续分包接收，重组完后再处理
- 安全保护: 超过 20KB 自动丢弃，防止缓冲区溢出

#### 6.1.4 BLE 指令处理 (`bluetooth_se_do.cpp`)

**功能说明**: 解析 BLE 接收到的 "cT" 指令并执行对应动作。

| 指令前缀 | 子命令 | 功能分类 |
|---------|--------|---------|
| `cTW` (WiFi) | `1`/`2`/`3`/`4`/`5`/`7`/`8`/`9` | 开启/重启/关闭 WiFi / 配网 / MQTT 凭证 / 直连修复 / 传感器配对 / 传感器配置 |
| `cTI` (IO) | `1`/`2`/`3` | IO 测试(已禁)/启动链路/复位 STM32 |
| `cTA` (mDNS) | `1` | 重启 MdnsAccess 自动发现 |

---

#### 6.1.5 配网与 MQTT 凭证管理 (`pair_mode.cpp`)

**功能说明**: 实现两步配网协议和 cTW5 MQTT 凭证获取/验证，是整个设备配对的核心逻辑。

**两步配网协议**:
```
[第1步] 手机发送 cTW4-{"ssid":"xxx","password":"yyy"}
  → PairTask 接收 → 更新 ssid/password → wifi1_restart() → WiFi 重连
  → g_pairState = PAIR_WIFI_DONE (2 分钟内等待第2步)

[第2步] 手机发送 cTW4-{"servername":"192.168.197.21","port":8142}
  → 必须在第1步后 120 秒内完成
  → 保存到 g_serverName / g_serverPort
  → 回复 cTW-received
```

**cTW5 双模式**:

| 模式 | 手机发送 | ESP32 动作 | 成功后回复 |
|------|---------|-----------|-----------|
| ① 凭证请求 | `{"account":"admin","totp":"849063"}` | HTTP POST `/api/pair` → 获取 MQTT 凭证 → 测试 MQTT 连接 | `cTW-received` |
| ② MQTT 验证 | `{"mqtt_server":"...","mqtt_port":1883}` | 直接连接 MQTT Broker 测试（不做 HTTP） | `cTW-received` |

**说明**: 上述临时测试仍使用 `PubSubClient`；常驻 MQTT 指令监听已迁移到 `mqtt_command.cpp` 的 ESP-MQTT 客户端。

**凭证请求完整链路**:
```
BLE: cTW5-{"account":"admin","totp":"849063"} (或 CSV 格式 cTW5-admin,849063)
  → cTW5_Task (Core 1, 一次性)
  → 解析 account/otp，获取 BLE MAC
  → WiFi 连通性检查
  → HTTP POST /api/pair → {"username","otp","ble_mac"}
        ↑ 检测 g_netTaskSuperseded，若被超驰则立即中断返回
  → 解析响应 → 存储 g_mqtt_client_id / g_mqtt_password / g_mqtt_broker
  → pair_mqtt_nvs_save() 持久化到 NVS
  → MQTT Connect (PubSubClient, port 1883)
        ↑ 入口处同样检测超驰标志
  → publish "esp32/{bleMac}/status" = {"status":"online"}
  → 成功 → BLE 回复 cTW-received
  → 启动 MQTT 指令监听 (mqtt_cmd_init)
```

**MQTT 验证模式**:
```
BLE: cTW5-{"mqtt_server":"192.168.197.21","mqtt_port":8142}
  → cTW5_Task
  → 直接 PubSubClient.connect(g_mqtt_client_id, "", g_mqtt_password)
  → publish 测试消息
  → 成功 → cTW-received
  → 不做任何 HTTP 请求
```

**协作式任务取消（cTW5/cTW7 互斥增强）**:
```
新任务到达时:
  g_netTaskSuperseded = true    ← 通知旧任务
  g_netTaskHandle = NULL        ← 清空句柄

旧任务检测点:
  ① 状态机主循环每次迭代
  ② ctw5_handle_cred_http() 的 8 秒 HTTP 等待循环
  ③ ctw5_handle_verify_mqtt() 入口
  ④ ctw5_handle_cred_mqtt() 入口

检测到超驰后: 立即中断当前操作 → 清理资源 → vTaskDelete(NULL)
```

**关键全局变量**:
| 变量 | 类型 | 用途 |
|------|------|------|
| `g_serverName[64]` | `char[]` | HTTP 服务器地址（配网第 2 步保存） |
| `g_serverPort` | `uint16_t` | HTTP 服务器端口 |
| `g_mqtt_client_id[32]` | `char[]` | MQTT 客户端 ID（凭证请求获取） |
| `g_mqtt_password[64]` | `char[]` | MQTT 密码 |
| `g_mqtt_broker[64]` | `char[]` | MQTT Broker URL |
| `g_stored_username[64]` | `static char[]` | 首次凭证请求的 username（内部使用） |
| `g_stored_otp[64]` | `static char[]` | 首次凭证请求的 otp（内部使用） |
| `g_sensor_config` | `IPhoneSensorConfig_t` | `iphone_sensor.cpp` | iPhone 传感器服务器配置（IP + 端口） |
| `s_ctw8_received` | `static bool` | `iphone_sensor_pair.cpp` | cTW8 是否已到达（配对窗口开关） |
| `s_ctw8_tick_ms` | `static uint32_t` | `iphone_sensor_pair.cpp` | cTW8 到达时间戳（3 分钟窗口计时） |

---

#### 6.1.6 直连 WiFi 修复 (`repair_mode.cpp`)

**功能说明**: 实现 cTW7 指令——手机通过 BLE 直接下发 WiFi 凭证并重连，覆盖已有配网信息，完成后启动 MQTT 指令监听。

**控制流**:
```
BLE: cTW7-{"ssid":"xxx","password":"yyy"}
  → bluetooth_se_do.cpp 解析 cTW7 前缀
  → pair_repair_cTW7(json) → 创建 repair_cTW7_task (Core 1)
  
  repair_cTW7_task:
  ├─ 1. 解析 WiFi 凭证 JSON
  ├─ 2. 若 WiFi 已连且凭证一致且时间已同步 → 跳过重连
  ├─ 3. 保存新凭证，关闭 WiFi 射频（先调用 ntp_stop_udp() 安全释放 UDP）
  ├─ 4. WiFi.begin() 等待连接，最长 15 秒（150×100ms）
  │    ├─ 成功 → 继续
  │    └─ 失败 → BLE 回复 cTW-failed，恢复 wifiTask
  ├─ 5. MQTT 指令监听处理分支（三选一）:
  │    ├─ 监听已在运行 → 跳过，不做任何操作
  │    ├─ 有凭证但未启动 → 发布上线状态 → 启动监听 (mqtt_cmd_init)
  │    └─ 无凭证 → 跳过
  └─ 6. 自删除
```

**关键特性**:
- **协作式任务取消**: 通过 `g_netTaskSuperseded` 通知旧 cTW5_Task 自行退出（不强制删除，避免损坏网络栈）
- **条件化 MQTT 启动**: 仅在监听未运行且有凭证时启动，避免重复初始化和空转
- **WiFi 连接循环中检测超驰**: 等待连接时检测 `g_netTaskSuperseded`，被超驰时立即退出
- **安全关射频**: 调用 `ntp_stop_udp()` 释放 UDP 后再关闭 WiFi，防止 lwIP 悬空指针
- **临时阻塞 wifiTask**: 设置 `wifi_forced_off=true` 防止后台 wifiTask 干扰

---

#### 6.1.7 MQTT 指令监听 (`mqtt_command.cpp`)

**功能说明**: 基于 ESP-MQTT (`esp_mqtt_client`) 实现 MQTT 指令监听与分发。ESP-MQTT 库内部管理 TCP 连接、keepalive、自动重连和任务调度，应用层只需注册事件回调。

**架构**: 事件驱动（无应用层保活任务）
```
mqtt_cmd_init()
  ├─ 获取 BLE MAC → 构造主题
  ├─ 解析 broker URI（支持 localhost 自动替换为配网服务器地址）
  ├─ esp_mqtt_client_init(&cfg)
  ├─ esp_mqtt_client_register_event(ANY → mqtt_event_handler)
  └─ esp_mqtt_client_start()
        │
        ▼
MQTT_EVENT_CONNECTED ──→ 订阅 esp32/{bleMac}/relay
MQTT_EVENT_DATA     ──→ mqtt_handle_data() → JSON 解析 → 命令表分发
MQTT_EVENT_DISCONNECTED ──→ 日志记录（ESP-MQTT 自动重连）
MQTT_EVENT_ERROR    ──→ 日志记录
```

**命令表**:
| 命令 | 处理函数 | 功能 | 参数格式 |
|------|---------|------|---------|
| `sample` | `mqtt_cmd_action_sample()` | 空操作示例 | `{}` |
| `ping` | `mqtt_cmd_action_ping()` | 在线探测，回复 ACK | `{}` |
| `move` | `mqtt_cmd_action_move()` | 运动控制，转发 STM32 | `{"speed":0,"speed_x":0.05,"speed_y":0.29,"steering":0.05}` |

**主题**:
- 订阅: `esp32/{bleMac}/relay`
- 指令响应: `esp32/{bleMac}/resp`
- 传感器上报: `esp32/{bleMac}/sensors`（`MqttSensor` 任务发布）

**MQTT 配置**:
| 参数 | 值 |
|------|-----|
| 库 | ESP-MQTT (`esp_mqtt_client`) |
| Keepalive | 15 秒 |
| 自动重连 | 启用（ESP-MQTT 默认 10s 间隔） |
| 凭证 | `g_mqtt_client_id` / `g_mqtt_password` |

**API 接口**:
| 函数 | 说明 |
|------|------|
| `mqtt_cmd_init()` | 初始化 ESP-MQTT 客户端并启动（双重初始化保护） |
| `mqtt_cmd_disconnect()` | 断开清理：取消注册事件 → stop → destroy |
| `mqtt_cmd_reinit()` | 热重启：先 disconnect 再 init（凭证变更时使用） |
| `mqtt_cmd_is_initialized()` | 查询是否已初始化 |

**集成位置**:
- `main.cpp` → `system_setup()`: 开机即调用 `mqtt_cmd_init()`（若 NVS 中已有 broker 凭证则直接起监听）
- `pair_mode.cpp`: cTW5 获取 MQTT 凭证成功后 → `mqtt_cmd_init()`
- `repair_mode.cpp`: cTW7 启动时 → 若监听未运行且有凭证 → `mqtt_cmd_init()`
- `wifi_connect_1.cpp`: `IP_EVENT_STA_GOT_IP` 与“从 FORCED_OFF 恢复”时 → `mqtt_cmd_init()`（内部有 `g_mqttInitialized` 守卫，不会重复初始化）

**传感器数据上报 (`mqtt_sensor_feed` + `MqttSensor` 任务)**:
```
iphone_sensor_share_feed() 检测到 84B 完整包
  → mqtt_sensor_feed(data, 84) → xQueueOverwrite(s_sensor_queue, 1)  ← 队列深度1，只保最新帧
       ↓ (Core 1 任务 mqtt_sensor_report_task)
  ├─ 有新帧 → mqtt_sensor_publish(完整 84B → JSON: accel/gyro/orient/gps + stm32.online)
  ├─ 无帧且超过 1s → 心跳帧 (仅 ts + stm32.online)
  └─ MQTT 未连接 (g_mqttConnected=false) → 不发布，等重连后补发最新帧
```
- 队列常量: `MQTT_SENSOR_QUEUE_LEN=1`、`MQTT_SENSOR_TASK_STACK=4096`、`MQTT_SENSOR_TASK_PRIO=1`、`MQTT_SENSOR_HEARTBEAT_MS=1000`、`MQTT_SENSOR_PKT_LEN=84`
- 任务由 `mqtt_cmd_init()` 创建一次（`s_sensor_task_handle`/`s_sensor_queue` 判空），reinit 时保留

**崩溃防范**:
1. 基于 ESP-MQTT 稳定驱动，内置自动重连，无需应用层状态机
2. 回调中访问的全局变量在单线程上下文中，无竞态
3. 所有字符串操作使用 `strlcpy`/`snprintf` 防止缓冲区溢出
4. 双重初始化保护：`mqtt_cmd_init()` 多次调用仅首次生效
5. JSON 使用栈分配 `JsonDocument`，payload 先复制到本地缓冲区后再解析

---

### 6.2 drivers 模块 — 外设驱动

#### 6.2.1 I²C 硬件检测 (`hardware_detect.cpp`)

**功能说明**: 扫描 I²C 总线，枚举所有从设备地址 (0x01~0x7E)，打印发现结果。

#### 6.2.2 LED 呼吸灯 (`led_pwm_blink.cpp`)

**功能说明**: 使用 ESP32 LEDC 外设产生 PWM 信号驱动板载 LED，实现呼吸灯效果。

**LEDC 外设参数**:
| 参数 | 值 |
|------|-----|
| 引脚 | GPIO2 |
| LEDC 通道 | 0 |
| 分辨率 | 8 位 (0~255) |
| 频率 | 5 kHz |
| 占空比范围 | 0→255→0 循环 |
| 步进值 | 2 |
| 更新时间 | 10ms |

**LED 呼吸灯效果**: 亮度从灭→最亮 (爬升 ≈ 1.28s)，再从最亮→灭 (下降 ≈ 1.28s)，完整周期约 2.56 秒。

#### 6.2.3 OLED 屏幕显示 (`screendisplay.cpp`)

**功能说明**: 驱动 SSD1306 OLED 屏幕，实时显示系统信息和 3D 旋转立方体。

**屏幕参数**:
| 参数 | 值 |
|------|-----|
| 控制器 | SSD1306 |
| 分辨率 | 128×64 像素 |
| I²C 地址 | 0x3C |
| 驱动库 | Adafruit SSD1306 + GFX |

**显示布局 (每帧刷新)**:
```
┌──────────────────────────────────┐
│ Heap: 123456       ┌──────────┐  │
│ Max: 98765         │  3D      │  │
│ Min: 54321         │  旋转     │  │
│ FPS: 30            │  立方体   │  │
│ WiFi: ON           │          │  │
│ BLE: CONN          └──────────┘  │
│ D: 05-08                         │
│ T: 14:30:25                      │
└──────────────────────────────────┘
```

**3D 立方体渲染**:
- 8 个顶点、12 条边 (线框模式)
- 3 轴旋转: X 轴速度 / Y 轴速度 / Z 轴速度 = 1 : 0.7 : 0.3
- 边长: 11 像素, 位于屏幕右上角

**FPS 统计**: 每秒计算一次，用于评估系统渲染性能。

---

### 6.3 system 模块 — 系统服务

#### 6.3.1 系统监控 (`system_mon.cpp`)

**功能说明**: 监控 ESP32 系统运行状态，包括堆内存使用情况和 CPU 信息。

**数据结构**:
```cpp
typedef struct {
    uint32_t free_heap;    // 当前剩余堆内存 (字节)
    uint8_t  cpu_usage;    // CPU 占用率 (0-100, 当前占位)
    uint8_t  cpu_temp;     // CPU 温度 (可选)
} SystemStatus_t;
```

**监控信息**: 每 10 秒通过串口打印 `free_heap`、`max_alloc`、`min_free`。

#### 6.3.2 时间同步 (`time.cpp`)

**功能说明**: 实现双重时间同步机制 — 在线通过 NTP 协议从阿里云获取标准时间，离线通过 UART 与 STM32 交互同步。

**在线同步 (NTP)**:
| 参数 | 值 |
|------|-----|
| NTP 服务器 | `ntp.aliyun.com` / `ntp1.aliyun.com`（超时后轮换 `g_ntpServerIdx`，UDP:123） |
| 本地端口 | 6603 |
| 响应超时 | 2000ms（`responseTimeout`，非 500ms） |
| 重试策略 | `5s × 2^failCount`, failCount>4 时固定 60s（上限 60s） |
| 最大失败次数 | 15 次（达到后停止主动重试，仍等 `notifyNetworkUp()` 重置） |
| 同步成功后 | 立即 `sendTimestampToStm32()` 下发时间（无需等下一次校准周期） |
| 网络触发 | `notifyNetworkUp()` — 网络连通后重置 NTP 状态强制同步（设 `g_timeSynced=false`、清计数、清上次请求时间） |
| UDP 安全关停 | `ntp_stop_udp()` — 关 WiFi 射频前调用，避免 lwIP 悬空指针 |

**离线同步 (UART)**:
| 参数 | 值 |
|------|-----|
| 请求命令 | `CMD_TIME_REQ (0x20)` + mode 字节 |
| 响应命令 | `CMD_TIME_DATA (0x21)` + `T:UnixTs` |
| 响应超时 | 1000ms |
| 校准阈值 | 两端时间差 ≥ 1 秒时触发校准 |

**校准策略**:
```
在线模式: ESP32(NTP) 为基准 → 下发时间给 STM32
  └─ 仅触发一次（g_onlineSyncTriggered 防重复）
离线模式: STM32 为基准 → 若 ESP32 本地时间无效或漂移≥1s, 采用 STM32 时间
  └─ 仅触发一次（g_offlineCheckTriggered 防重复）
```

**校准状态机 (processTimeSyncFSM)**:
```
每 100ms 执行 syncTimeIfNeeded():
├─ NTP 请求 (WiFi 连上时)
│  ├─ 指数退避: 5s × 2^failCount (failCount>4 时固定 60s)
│  ├─ 服务器: ntp.aliyun.com / ntp1.aliyun.com:123, 本地端口 6603
│  ├─ 响应超时: 2000ms
│  └─ 最大失败: 15 次
├─ 网络状态切换检测
│  ├─ 断网→联网: 重置 g_onlineSyncTriggered（允许在线校准）
│  └─ 联网→断网: 重置 g_offlineCheckTriggered（允许离线校准）
├─ 在线校准: WiFi 连上后触发 1 次
│  ├─ sendTimeRequestToStm32(false) → 等待 STM32 返回时间戳
│  └─ 收到后对比: 相差 ≥1s → sendTimestampToStm32() 下发校准
└─ 离线校准: WiFi 断开后触发 1 次
   ├─ sendTimeRequestToStm32(true) → 等待 STM32 返回时间戳
   └─ 收到后对比: 本地无效或相差 ≥1s → 采用 STM32 时间
```

**UART 请求超时**: 1 秒内未收到响应，清除 pending 标志，等待下次网络状态切换触发。

#### 6.3.3 电压监测 (`votlage_monitor.cpp`)

**功能说明**: 监测系统供电电压，当电压低于阈值时自动终止呼吸灯 PWM 任务，切换为 GPIO 快速闪烁报警模式。

**配置参数**:
| 参数 | 值 |
|------|-----|
| ADC 通道 | ADC1_CHANNEL_6 (GPIO34) |
| ADC 精度 | 12 位 |
| 电压阈值 | 2.0V (2000mV) |
| 采样次数 | 5 次取平均 |
| 消抖次数 | 连续 3 次低于阈值才触发 |
| 检测间隔 | 200ms |

**增强保护**:
- **ADC 引脚未连接检测**: 当 ADC 原始平均值低于 `ADC_RAW_VALID_MIN (50)` 时判定引脚悬空，跳过电压检测，避免误触发报警
- **日志限频**: 正常电压每 5 秒打印一次，引脚未连接每 10 秒打印一次，故障日志无限制
- **优先级**: 绑定 Core 0，优先级 10（最高）

**报警行为**:
1. 调用 `vTaskDelete(breathTaskHandle)` 终止呼吸灯任务
2. 重置 LED_PIN 为纯 GPIO 输出
3. 进入无限循环：LED 以 100ms 间隔快速闪烁
4. 喂狗 `esp_task_wdt_reset()` 防止任务触发看门狗复位

**⚠️ 注意**: 该模块在 `main.cpp` 的 `system_setup()` 中被注释（`//startVoltageMonitor();`），当前未启用。

#### 6.3.4 NVS 持久化存储 (`nvs_saved.cpp`)

**功能说明**: 利用 ESP32 Preferences (NVS) 库实现 MQTT 凭证、WiFi 凭证和服务器信息的断电持久化存储。

**MQTT 凭证存储（命名空间 `mqtt_creds`）**:
| 键名 | 存储变量 | 类型 |
|------|---------|------|
| `client_id` | `g_mqtt_client_id` | String |
| `password` | `g_mqtt_password` | String |
| `broker` | `g_mqtt_broker` | String |
| `server` | `g_serverName` | String |
| `port` | `g_serverPort` | UShort |

**WiFi 凭证存储（命名空间 `wifi_creds`）**:
| 键名 | 存储变量 | 类型 |
|------|---------|------|
| `ssid` | `ssid` | String |
| `password` | `password` | String |

**iPhone 传感器配置存储（命名空间 `iphone_sensor`）**:
| 键名 | 存储变量 | 类型 |
|------|---------|------|
| `server_ip` | IP 字符串 | String |
| `server_port` | 端口号 | UShort |

**mDNS 访问配置存储（命名空间 `mdns_access`）**:
| 键名 | 存储变量 | 类型 |
|------|---------|------|
| `host` | mDNS 主机名 | String |
| `port` | HTTP 端口 | UShort |

**函数接口**:
- `pair_nvs_init()` — 系统启动时调用，从 NVS 加载 MQTT 凭证；由 `main.cpp` 的 `connect_setup()` 调用
- `pair_mqtt_nvs_save()` — cTW5 凭证获取成功后调用，保存 MQTT 凭证到 NVS
- `pair_mqtt_nvs_load()` — 内部加载 MQTT 凭证
- `pair_wifi_nvs_save()` — 在任务上下文中保存 WiFi 凭证（`pair_handle_idle`、`repair_cTW7_task`、回退路径）
- `pair_wifi_nvs_load()` — 加载 WiFi 凭证到全局变量；**由 `wifi1_task()` 启动时调用**（先 NVS 后硬编码默认值）
- `pair_nvs_save_sensor(ip, port)` — 保存 iPhone 传感器服务器 IP/端口
- `pair_nvs_load_sensor(ip, ip_size, port)` — 加载传感器配置
- `pair_nvs_save_mdns_access(host, port)` — 保存 mDNS 访问主机名/端口（cTW9 配置成功后同步写入，供 MdnsAccess 任务使用）
- `pair_nvs_load_mdns_access(host, host_size, port)` — 加载 mDNS 访问配置

**⚠️ 保存时机注意事项**: 禁止在 NimBLE 回调中直接调用 `pair_parse_wifi_json` + `pair_wifi_nvs_save()`，NVS/ArduinoJson 操作在 BLE 回调栈中不安全，会导致崩溃。

---

### 6.4 io 模块 — UART 串口协议栈

#### 6.4.1 协议栈架构

```
┌──────────────────────────────────┐
│    上层调用接口                    │
│  io_send_data()                   │
│  io_HeartbeatLoopProbe()          │
│  TimeSync_OnStm32TimeRequest()   │
├──────────────────────────────────┤
│    协议层                         │
│  Protocol_Pack() / ParseByte()    │
│  io_SendPacket() / ProcessRxData()│
├──────────────────────────────────┤
│    驱动层                         │
│  io_hardware_init_stm32()         │
│  uart_write_bytes / read_bytes    │
│  gpio 握手信号控制                │
└──────────────────────────────────┘
         │
    ┌────┴────┐
    │ STM32   │
    │ 下位机   │
    └─────────┘
```

#### 6.4.2 硬件配置

| 参数 | 值 |
|------|-----|
| UART 外设（STM32 通信） | UART_NUM_2 (io.h 中还定义了 `UART_NUM = UART_NUM_1` 供本地测试用) |
| 波特率 | 115200 |
| 数据位 | 8 |
| 校验位 | 无 |
| 停止位 | 1 |
| 流控制 | 无 |
| RX 缓冲 | 2048 字节 |
| TX 缓冲 | 2048 字节 |

#### 6.4.3 接收状态机

```
IDLE ── 收到 0xAA ──→ HEADER1 ── 收到 0x55 ──→ HEADER2
  ↑                      ↑                        ↓ (读取 LEN)
  │                      └── 非 0x55 ────→ IDLE    ↓ (LEN 超范围 → IDLE)
  │                                                ↓
  │                                              LEN ← 开始计算 CHECKSUM
  │                                                ↓ (读取 CMD)
  │                                              CMD ← 累加 CHECKSUM
  │                                           ┌────┴────┐
  │                              ┌─ LEN>1 ─→ DATA (循环读取)
  │                              │              ↓ (读完)
  │                              └─ LEN≤1 ─→ CHECKSUM
  │                                            ↓
  └───────── 校验失败 ──────── CHECKSUM ← 校验成功 → 回调处理
```

#### 6.4.4 心跳保活机制

- STM32 定期发送 `CMD_HEARTBEAT(0x01)` 心跳包
- ESP32 接收后回复 ACK (`0x00 0x00`)
- `g_last_rx_tick` 记录最后接收时间
- `UART_Connected_Flag`: 3 秒内未收到任何数据自动置 0
- 心跳间隔统计: `g_last_heartbeat_interval_ms`
- **应答去重**: 仅对非 ACK 心跳（负载非 `00 00`）回复，避免双方互相应答刷屏

#### 6.4.5 发送封装

```cpp
int io_SendPacket_Min(uint8_t cmd, const uint8_t *payload, uint16_t len);
void io_send_data(uint8_t cmd, uint8_t *data, uint16_t len);
```
- `io_send_data()` 提供互斥锁保护 (`io_send_mutex`)
- 发送前拉高 `GPIO4` (TX_SIGNAL_PIN) 通知 STM32
- 发送完毕拉低，设置 `shared_data.transfer_done = true`

---

### 6.5 hspi 模块 — HSPI 高速 SPI 主从切换驱动

#### 6.5.1 功能说明

基于 ESP32 HSPI 外设实现 SPI 主从切换通信通道，与 STM32 建立高速双向数据链路（备用通道，独立于 UART）。当前主流程由 `main.cpp` 调用 `hspi_slave_init()` 启动从机模式，但驱动内部同时保留主机循环、角色切换与外部恢复请求能力。

**SPI 引脚定义**:
| 引脚 | 功能 | 说明 |
|------|------|------|
| GPIO13 | MOSI | SPI 主机输出/从机输入 |
| GPIO12 | MISO | SPI 主机输入/从机输出 |
| GPIO14 | SCLK | SPI 时钟 |
| GPIO15 | CS | 片选信号 |
| GPIO32 | RDY | 数据就绪信号线，仅 `hspi.h` 中保留 `HSPI_RDY_PIN` 宏，项目中从未使用（RDY 由任务循环自行管理） |

**配置参数**:
| 参数 | 值 |
|------|-----|
| SPI 宿主 | **VSPI_HOST (SPI3)**，但引脚重映射到 GPIO12~15（宏名 `HSPI_*`），故常被称为 HSPI |
| SPI 模式 | Mode 0 (CPOL=0, CPHA=0)，需与 STM32 一致 |
| 最大传输长度 | 1024 字节 |
| 发送队列深度 | **256 个 TX 槽** + 5 个 RX 槽（TX 曾从 5→256 扩槽应对传感器高频数据） |
| 驱动队列大小 | 3 |
| DMA 通道 | SPI_DMA_CH_AUTO |
| 事务超时 | **5000ms**（`SPI_TRANS_TIMEOUT_MS`，超时自动重建驱动）；空事务等待主机时钟 100ms |
| 帧校验 | 可选（`HSPI_FRAME_CHECK_ENABLE`），默认关闭 |

#### 6.5.2 工作机制

**循环入口**: `hspi_slave_task()`（`hspi_tran.c:893`），在 `hspi_slave_init()` 中通过 `xTaskCreatePinnedToCore(..., 0)` 创建为 **FreeRTOS 任务**，优先级 5，栈 4096，**固定 Core 0**。

**设计原则：角色驱动 + 连续就绪**
```
      ┌────────────────────────────────┐
      │       hspi_slave_task          │
      │    (FreeRTOS 任务, 优先级 5)    │
      │                                │
      │  ① 检查是否需要角色切换        │
      │  ② 当前为 Slave → 执行 slave   │
      │     当前为 Master → 执行 master │
      │                                │
      │  ③ 失败/超时 → 重建驱动        │
      │  ④ 外部可通过 recovery 请求恢复 │
      │                                │
      │  ⑤ 回到 ①                      │
      └────────────────────────────────┘
                 │
          SPI 全双工事务
                 │
          ┌──────┴──────┐
          │   STM32     │
          │  (SPI 主机)  │
          └─────────────┘
```

**关键改进（相比旧版空闲轮询机制）**:
- `hspi_slave_task()` 根据 `s_requested_role` 在 slave/master 两条路径间切换
- `hspi_rebuild_driver()` 只做驱动销毁/重建，不再依赖 CS 侧的强行接管
- `hspi_slave_request_recovery()` 由外部模块触发，驱动链路恢复不再完全依赖自动重试
- 当前仍以连续就绪方式服务 STM32 主机，但异常恢复流程更明确

**接收分发** (`hspi_dispatch_rx_data`):
- 当 `HSPI_FRAME_CHECK_ENABLE = 1` 时：验证 magic(0xAA55) + length + XOR checksum，仅分发有效帧的 payload
- 关闭时：透传裸数据（与旧 STM32 固件兼容）
- 分发方式：实时回调 `s_rx_callback` + RX 队列 `s_hspi_rx_queue`（两种可并存）

#### 6.5.3 健康管理

- 连续 3 次传输失败标记链路断连（`s_link_active = false`）
- 断连后清空 TX/RX 队列，避免继续向坏链路投递事务
- 外部恢复请求通过 `hspi_slave_request_recovery()` 触发；任务里会检查 `s_recovery_requested`
- 单次超时或重建失败会走 `hspi_rebuild_driver()`（`spi_slave_free` + `spi_slave_initialize`）
- 当前代码明确不在重建流程里操作 CS 引脚，避免与 STM32 的硬件 NSS 冲突

##### CS 防卡死保护

如果 STM32 在 SPI 传输中挂死且 CS 引脚保持低电平，`spi_slave_free()` 可能因为仍有挂起事务而阻塞；当前实现只做状态检查和日志告警，不再强行接管 CS。

`hspi_rebuild_driver()` 的当前策略：
1. 调用 `spi_slave_free()` 前仅检查 CS 引脚（GPIO15）电平并记录日志
2. 若 CS 低电平，仅提示 STM32 可能仍在占用总线
3. 直接调用 `spi_slave_free()` / `spi_slave_initialize()` 完成重建
4. 由上层在需要时再次触发 `hspi_slave_request_recovery()`

#### 6.5.4 API 接口

| 函数 | 说明 |
|------|------|
| `hspi_slave_init()` | 初始化 SPI 从机驱动、GPIO、队列、任务（开机自动调用） |
| `hspi_slave_send(data, len)` | 上层数据发送接口（非阻塞，压入队列后返回） |
| `hspi_slave_register_rx_callback(cb)` | 注册 RX 实时回调（SPI 任务上下文调用，禁止阻塞） |
| `hspi_slave_recv(buf, max_len, timeout_ms)` | 轮询接收 RX 数据（从 RX 队列读取，独立于回调） |
| `hspi_slave_is_link_active()` | 查询 SPI 链路是否活跃 |
| `hspi_slave_reset()` | 复位从机状态：清空队列、重置计数器、拉低就绪信号 |
| `hspi_slave_request_recovery()` | **请求链路恢复**（外部触发）。断连后任务停止重试，调用此函数触发一次恢复尝试 |


---

### 6.6 sensors 模块 — iPhone 传感器

#### 6.6.1 iPhone 传感器配对 (`iphone_sensor_pair.cpp`)

**功能说明**: 通过 BLE 指令 `cTW8`/`cTW9` 实现 iPhone 传感器服务器 IP/端口的配置下发与持久化。

**配对协议**:
```
cTW8 ─→ 激活 3 分钟配对窗口（记录时间戳）
cTW9-{json} ─→ 校验窗口（cTW8 已到达 + 3 分钟内）
  ├─ 有效 → 解析 {"ip":"...","port":5678}
  │         → 更新 IPhoneSensorConfig_t
  │         → 写入 NVS (命名空间 iphone_sensor)
  │         → 回复 cTW-received
  │         → 重置 cTW8 标记
  └─ 无效 → 静默丢弃（窗口未激活或已超时）
```

**关键机制**:
- 后台任务 `SensorPair` (Core 1, 3072 栈) 永久运行，通过队列接收 MSG_CTW8 / MSG_CTW9 消息
- 3 分钟配对窗口硬超时保护，超时后自动失效
- 防重入：需要 cTW8 先到达，cTW9 才能被接受

**API 接口**:
| 函数 | 说明 |
|------|------|
| `iphone_sensor_pair_handle_ctw8()` | 处理 cTW8 指令，激活配对窗口 |
| `iphone_sensor_pair_handle_ctw9(json, len)` | 处理 cTW9 指令，校验窗口并保存配置 |
| `iphone_sensor_pair_reset()` | 重置配对状态 |

#### 6.6.2 iPhone 传感器数据接收 (`iphone_sensor.cpp`)

**功能说明**: 通过 UDP 接收 iPhone SensorStream 服务推送的传感器数据包。

**配置参数**:
| 参数 | 值 |
|------|-----|
| UDP 监听端口 | 5678（`IPHONE_SENSOR_MDNS_PORT`，`iphone_sensor_init()` 先置默认再从 NVS 加载覆盖） |
| 默认服务器 IP | `yangguangdeiPhone.local`（NVS 无记录时自动写回 NVS；非空才 `begin()` 绑定） |
| 轮询间隔 | 50ms |
| UDP 缓冲区 | 1472 字节（以太网 MTU 内最大 UDP 载荷） |
| 停止超时 | 1000ms |
| 数据出口 | 收到任何包 → `iphone_sensor_share_feed()`（70B 下发 HSPI + 84B 上报 MQTT，见 §6.11.1） |

**API 接口**:
| 函数 | 说明 |
|------|------|
| `iphone_sensor_init()` | 初始化配置，从 NVS 加载 IP/端口 |
| `iphone_sensor_start()` | 创建 UDP 接收任务 `iPhoneSensor`（3072 栈） |
| `iphone_sensor_stop()` | 停止任务（优雅退出标志 + 超时兜底） |
| `iphone_sensor_get_config()` / `set_config()` | 读写配置 |
| `iphone_sensor_save_config()` / `load_config()` | NVS 持久化（委托至 `nvs_saved.cpp`） |
| `iphone_sensor_is_running()` | 查询任务是否在运行 |

**集成方式**: 不集成到 `main.cpp` 主循环；由 `iphone_sensor_start()` 独立创建任务，而 **cTW9 配对成功后 `iphone_sensor_pair.cpp` 会自动调用它**（见 §6.6.1），因此正常路径无需手动启动。

#### 6.6.3 mDNS 主机名解析 (`mdns_resolver.cpp`)

**功能说明**: 封装 ESP-IDF `mdns_query_a()`，将 `.local` mDNS 主机名解析为 IPv4 地址字符串。用于 iPhone 传感器自动发现（无需 BLE 配对即可获取服务器 IP）。

**API 接口**:
| 函数 | 说明 |
|------|------|
| `mdns_resolve_host(hostname, timeout_ms, ip_str, ip_str_len)` | 查询 mDNS A 记录，结果写入点分十进制字符串 |

**依赖**: 底层 mDNS 协议栈 (`lib/mdns/`)，需先调用 `mdns_init()`。

---

### 6.7 main.cpp 启动流程

**功能说明**: 定义系统主入口和初始化流程，协调各模块按顺序启动。

**初始化顺序**:
```
setup()
  ├─ driver_setup()
  │    ├─ #if START_SCREEN_MODE (=0，当前禁用): initDisplay() → OLED 初始化
  │    └─ startBreathTask() → 创建 BreathLED 任务 (Core 0, 优先级 1, 栈 4096)
  ├─ connect_setup()
  │    ├─ esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT)
  │    ├─ wifi1_setup() → 创建 WiFi1Task (Core 0, 优先级 3, 栈 4096)
  │    ├─ ser_mdns_init() → 创建 mdns_task (优先级 5, 栈 4096)
  │    ├─ mdns_gr_init() → 创建 mdns_gr_task + mdns_gr_udp (均优先级 5, 栈 4096)
  │    ├─ pair_nvs_init() → 从 NVS 加载 MQTT 凭证
  │    ├─ xTaskCreatePinnedToCore(BLuetoothInit, ...) → 创建蓝牙初始化任务 (Core 1)
  │    ├─ startTimeSyncBackground() → 创建 TimeSync 任务 (Core 1, 优先级 3, 栈 4096)
  │    └─ mdns_access_start() → 创建 MdnsAccess 任务 (Core 1, 优先级 1, 栈 4096)
  └─ system_setup()
       ├─ xTaskCreatePinnedToCore(MonitorTask, ...) → 创建 Monitor 任务 (Core 1, 优先级 2, 栈 4096)
       ├─ startTimeSyncBackground() → 时间同步任务（重复调用安全）
       ├─ io_hardware_init_stm32() → 初始化 STM32 UART 链路
       ├─ app_main1_stm32() → 启动 UART 链路监控任务
       ├─ esp_coex_preference_set(ESP_COEX_PREFER_WIFI) → WiFi 共存优先级
       ├─ hspi_slave_init() → 初始化 HSPI 从机驱动
       │    └─ 创建 hspi_slave_task (优先级 5, 栈 4096)
       ├─ #if HSPI_TEST_ENABLE (=0): spi_auto_trigger() → 开机不触发（真正触发点在 loop()）
       └─ mqtt_cmd_init() → 开机即初始化 ESP-MQTT 监听 + 创建 MqttSensor 任务（需 NVS 已有 broker 凭证）
```

**主循环**:
```
loop()
  ├─ #if START_SCREEN_MODE: screen_refresh() → OLED 屏幕刷新
  ├─ io_HeartbeatLoopProbe() → UART 心跳监控
  └─ #if HSPI_TEST_ENABLE: spi_auto_trigger() → SPI 测试自动触发
```

**关键特性**:
- **SPI 自动触发**: UART 链路建立后发送 `CMD_SPI_TEST('spo')`，延时 2s 再 `spi_test_start()`；收到 STM32 回发的 `CMD_SPI_TEST` 也会启动（均需 `HSPI_TEST_ENABLE=1`）
- **MQTT 开机即启**: `system_setup()` 末尾调用 `mqtt_cmd_init()`；此后每次 `GOT_IP` / 从 FORCED_OFF 恢复都会再次调用（有 `g_mqttInitialized` 守卫）
- **线程绑定**: WiFi 任务固定 Core 0，蓝牙/配对任务固定 Core 1，HSPI/运动控制固定 Core 0，避免跨核竞争
- **延迟启动**: 蓝牙初始化任务在 `connect_setup()` 中创建，完成后自删除
- **mDNS 双重广播**: 服务广播 (`_littlecar._tcp`) + 传感器组广播 (`_littlecar-sensor._tcp`)
- **MdnsAccess 自动发现**: 启动后即对默认主机名 `yangguangdeiPhone.local:11325` 发起 mDNS 解析 → HTTP GET `/search`

---

### 6.8 system 模块 — 运动控制 (`move_control.cpp`)

**功能说明**: 实现 MQTT `move` 指令的解析限频与 UART 转发。采用队列解耦：Core 1 (MQTT 回调) 入队，Core 0 (MoveCtrlTask) 出队发送。

**架构**:
```
MQTT 回调 (Core 1)
  └─ move_control_send(speed, speed_x, speed_y, steering)
       └─ xQueueSend(s_move_queue, 不阻塞)
            │
            ▼
MoveCtrlTask (Core 0, 优先级 1, 栈 2048)
  ├─ xQueueReceive(100ms 超时)
  ├─ 限频检查: < 20ms 间隔 → 丢弃
  ├─ UART 连接检查: Uart_Connected_Flag == 0 → 丢弃
  ├─ 打包 4 个 float (16 字节 payload)
  └─ io_SendPacket_Min(CMD_MOVE, payload, 16)  [互斥锁保护]
```

**配置参数**:
| 参数 | 值 |
|------|-----|
| UART 命令 | `CMD_MOVE (0x22)` |
| 限频 | 50 Hz (`MOVE_MIN_INTERVAL_MS = 20ms`) |
| 队列深度 | 5 槽位 |
| 任务栈 | 2048 字节 |
| 任务核心 | Core 0 |

**API 接口**:
| 函数 | 说明 |
|------|------|
| `move_control_init()` | 创建队列和 Core 0 任务（双重初始化保护） |
| `move_control_send(speed, speed_x, speed_y, steering)` | 入队运动指令（非阻塞），返回 `"ok"` / `"rate_limited"` / `"not_initialized"` |

---

### 6.9 mDNS 服务广播 (`ser_mdns.cpp` [connect] + `mdns_gr.cpp` [sensors])

**功能说明**: 双模块 mDNS 广播架构。`ser_mdns.cpp` 广播 ESP32 主服务 `_littlecar._tcp`，使手机端可通过 `littlecar.local` 发现设备；`mdns_gr.cpp` 广播传感器组 `_littlecar-sensor._tcp`，用于 iPhone 传感器服务发现。两者通过全局标志 `g_mdns_initialized` 协调，避免并发 `mdns_init()` 导致 `ESP_ERR_NO_MEM`。

---

#### 6.9.1 主服务广播 (`ser_mdns.cpp`)

**功能说明**: 在局域网内广播 ESP32 的 mDNS 服务，注册 `_littlecar._tcp`。

**关键改进（相比旧版仅检查 g_networkStatus）**:
1. **`is_network_ready()` 双保险检测**: 同时检查 `g_networkStatus == 1` 和 `WiFi.status() == WL_CONNECTED`，解决 Arduino ESP32 的 `IP_EVENT_STA_GOT_IP` 事件处理器可能不触发导致 `g_networkStatus` 永不变成 1 的问题
2. **`READ_NET_STATUS()` 宏**: 使用 `*(volatile int *)&g_networkStatus` 强制重新读取，避免编译器优化缓存旧值
3. **`ser_mdns_attach_netif()` 显式网口绑定**: `mdns_init()` 后立即绑定 WiFi STA 网口并发送 IPv4 公告，弥补 `IP_EVENT` 可能在 `mdns_init()` 之前触发而错过的窗口
4. **断网时完整释放资源**: 调用 `stop_mdns_service()` （内部 `mdns_free()`）而非仅禁用 IP4，修复重连后无法重新初始化的问题
5. **`g_mdns_initialized` 全局标志**: `ser_mdns` 成功 init 后置 true，`mdns_free()` 时置 false，供 `mdns_gr` 查询

**控制流**:
```
ser_mdns_init()  [connect_setup() 中调用]
  └─ 创建 mdns_task (优先级 5, 栈 4096)
       └─ 每 1 秒执行:
            ├─ is_network_ready()? (g_networkStatus || WiFi.status)
            │   ├─ 从 0→1: start_mdns_service()
            │   │   ├─ mdns_init()
            │   │   ├─ ser_mdns_attach_netif() → 绑定 STA 网口 + IPv4 公告
            │   │   ├─ mdns_hostname_set("littlecar")
            │   │   ├─ mdns_instance_name_set("Little Car Server")
            │   │   ├─ mdns_service_add("_littlecar._tcp", port 9963)
            │   │   └─ g_mdns_initialized = true
            │   └─ 从 1→0: stop_mdns_service() → mdns_free() → g_mdns_initialized = false
            └─ 状态未变 → 跳过
```

---

#### 6.9.2 传感器组广播 (`mdns_gr.cpp`)

**功能说明**: 广播 `_littlecar-sensor._tcp` 服务，同时维护 UDP 监听端口 61913 用于接收传感器组设备探测报文。

**关键设计**:
1. **`g_mdns_initialized` 复用检测**: 若 ser_mdns 已完成 `mdns_init()`，则跳过 init 直接复用，避免重复 alloc
2. **`mdns_gr_attach_netif()` 独立网口绑定**: 无论是否复用 ser_mdns 的 init，均执行网口绑定，确保 IPv4 公告正常发出
3. **UDP 原生 socket 绑定**: 使用 `socket()/bind()/recvfrom()` 替代 `WiFiUDP`，解决 `WiFiUDP.begin()` 在边界条件下返回 true 但端口未实际绑定的问题；绑定后通过 `getsockname()` 确认
4. **断网时重置 `s_mdns_netif_attached`**: 确保重连后网口绑定不会被跳过
5. **`mdns_gr` 禁止调用 `hostname_set`/`instance_set`**: 避免内部发 BYE 包注销 ser_mdns 的服务

**控制流**:
```
mdns_gr_init()  [connect_setup() 中调用]
  ├─ 创建 s_log_queue (SensorStreamPacket_t，给 mdns_gr_log 消费)
  ├─ 创建 mdns_gr_task (优先级 5, 栈 4096, 无绑定)
  ├─ 创建 mdns_gr_udp_task (优先级 5, 栈 4096, 无绑定) — UDP 61913 数据入口
  └─ [SENSOR_SHARE_DEBUG=1] 创建 mdns_gr_log_task (优先级 3, 栈 4096)
       └─ 每 1 秒执行:
            ├─ is_network_ready()?
            │   ├─ 从 0→1:
            │   │   ├─ g_mdns_initialized? → 是：复用 ser_mdns 上下文
            │   │   │                       → 否：自行 mdns_init()
            │   │   ├─ mdns_gr_attach_netif() → 绑定网口（持续重试直到成功）
            │   │   └─ 注册 `_littlecar-sensor._tcp` 服务
            │   └─ 从 1→0:
            │       ├─ 仅在自己 init 时调用 mdns_free()
            │       └─ s_mdns_netif_attached = false
            └─ 状态未变 → 跳过

mdns_gr_udp_task:
  原生 socket → bind(端口 61913, SO_REUSEADDR) → getsockname 确认 → 10ms 非阻塞 recvfrom
    ├─ 收到 84B SensorStream 包 → 入 s_log_queue（日志任务） + iphone_sensor_share_feed()
    │     （→ 70B HSPI 下发 + 84B MQTT 上报；与 §6.6.2 的 5678 监听互为两条数据入口）
    ├─ 其他长度 → 打印原始内容（未知格式）
    ├─ recvfrom 错误 / 断网 → 关 socket，网络恢复后重建（bind 失败指数退避，上限 MDNS_RETRY_DELAY_MS）
```

**mDNS 配置**:
| 参数 | 值 |
|------|-----|
| 主机名 | `littlecar` |
| 实例名 | `Little Car Server` / `Little Car Sensor Group` |
| 服务类型 | `_littlecar._tcp` / `_littlecar-sensor._tcp` |
| 端口 | 9963 / — |
| UDP 监听端口 | 61913（仅 mdns_gr） |

**依赖**: ESP-IDF `mdns` 库 (`lib/mdns/`)。

---

### 6.10 sensors 模块 — mDNS 主机名自动发现 (`give_ip.cpp`)

**功能说明**: 系统启动后自动通过 mDNS 解析预设主机名（默认 `yangguangdeiPhone.local`），然后发起 HTTP GET `http://<host>:<port>/search`，用于自动发现 iPhone 传感器服务器（无需 BLE 配对即可获取服务器地址）。

**MdnsAccess 任务** (`mdns_access_task`):

```
connect_setup() → mdns_access_start()
  └─ 创建 MdnsAccess 任务 (Core 1, 优先级 1, 栈 4096)
       └─ 一次性任务，成功后自删除

mdns_access_task:
  ├─ 1. 从 NVS (mdns_access 命名空间) 加载 host/port
  │     └─ 回退到默认值: yangguangdeiPhone.local:11325
  ├─ 2. 指数退避重试循环（最多 3 次）:
  │    ├─ 若已是 IP 地址 → 跳过 mDNS 解析
  │    ├─ 否则 → mdns_resolve_host() 解析 mDNS A 记录
  │    │    └─ 失败 → 指数退避 1s, 2s, 4s（上限 10s）
  │    ├─ HTTP GET /search（原生 socket，8s 超时）
  │    │    ├─ 200 → 成功，退出循环
  │    │    ├─ 404 → 不重试，退出循环
  │    │    └─ 其他 → 重试
  │    └─ 检测停止请求 → 立即退出
  └─ 3. 清理退出 → vTaskDelete(NULL)
```

**API 接口**:
| 函数 | 说明 |
|------|------|
| `mdns_access_start()` | 创建一次性 MdnsAccess 任务（双重初始化保护） |
| `mdns_access_stop()` | 优雅停止任务（设置停止标志 + 2s 超时兜底删除） |
| `mdns_access_restart()` | 先 stop 再 start |

**配置参数**:
| 参数 | 值 |
|------|-----|
| 默认主机名 | `yangguangdeiPhone.local` |
| 默认端口 | 11325 |
| HTTP 路径 | `/search` |
| mDNS 超时 | 5000ms |
| 最大重试 | 3 次 |
| 最大退避 | 10s |
| NVS 命名空间 | `mdns_access` |

**数据流**:
```
connect_setup()
  └─ mdns_access_start() → mdns_access_task
       ├─ mDNS 解析: yangguangdeiPhone.local → 192.168.x.x
       ├─ HTTP GET http://192.168.x.x:11325/search
       └─ 收到 200 → 任务退出
```

---

### 6.11 sensors 模块 — iPhone 传感器 SPI 共享通道

#### 6.11.1 传感器数据转发 (`iphone_sensor_share.cpp`)

**功能说明**: 桥接层，将 iPhone UDP 传感器数据**拆分两路**：HSPI 下发 STM32（84B 包先剥离两个 64 位时钟戳 → **70B**）与 MQTT 上报服务器。

```
iPhone UDP (84B) → iphone_sensor.cpp → iphone_sensor_share_feed()
        ├─ (len==84) 剥离 imu/gps 时钟 → 70B → hspi_send_raw() → [S][R] 前缀 + 60Hz 限频 → HSPI → STM32
        ├─ (len==84) mqtt_sensor_feed(84B) → MqttSensor 任务 → esp32/{mac}/sensors
        └─ (len≠84)  原样透传给 hspi_send_raw()
```

**70B 下发布局** (little-endian): `00 | accel(12) gyro(12) quat(16) | 00 | lat(8) lon(8) alt(8) status(4)`

**API 接口**:
| 函数 | 说明 |
|------|------|
| `iphone_sensor_share_feed(data, len)` | 84B → 拆分下发 HSPI + MQTT 上报；非 84B → 原样转发 HSPI |

#### 6.11.2 HSPI 传感器数据封装 (`hspi_send.cpp`)

**功能说明**: 将原始传感器数据包装为 `[S][R][raw_data]` 格式后通过 HSPI 发送，内置 60Hz 速率限制。

**配置参数**:
| 参数 | 值 |
|------|-----|
| 最大频率 | 60 Hz |
| 最小间隔 | 16667 µs |
| 数据前缀 | `S` `R` (2 字节属性标签) |
| 最大传输长度 | `HSPI_MAX_TRANS_LEN` (与 hspi 共享) |

**API 接口**:
| 函数 | 说明 |
|------|------|
| `hspi_send_raw(data, len)` | 包装并发送传感器数据（60Hz 限频，超过静默丢弃） |
| `hspi_send_is_ready()` | 查询模块是否就绪 |

**依赖关系**: `iphone_sensor_share.cpp` → `hspi_send.cpp` → `hspi_tran.c` (`hspi_slave_send`)

---

## 7. 关键数据流与状态机

### 7.1 BLE 控制流
```
手机APP ──BLE──→ ESP32 BLE Server
  cTW1/cTW2/cTW3       ──→ WiFi 开关控制
  cTW4-{"ssid","pass"} ──→ 第1步：WiFi 配网
  cTW4-{"servername","port"} ──→ 第2步：保存 HTTP 服务器
  cTW5-{"account","totp"} ──→ 获取 MQTT 凭证 → 测试 MQTT 连接 → 启动 MQTT 指令监听
  cTW5-{"mqtt_server","mqtt_port"} ──→ 验证 MQTT 连通性
  cTW7-{"ssid","pass"} ──→ 直连 WiFi 修复 → 启动 MQTT 指令监听
  cTW8                  ──→ 开启 iPhone 传感器 3 分钟配对窗口
  cTW9-{"ip","port"}    ──→ 在配对窗口内配置传感器服务器信息 → NVS 持久化
  cTI2/cTI3             ──→ STM32 链路控制
  cTA1                  ──→ 重启 MdnsAccess mDNS 自动发现
```

### 7.2 时间同步数据流
```
[在线] NTP服务器 → ESP32 → STM32 (通过 UART CMD_TIME_DATA)
[离线] STM32 RTC → ESP32 (通过 UART CMD_TIME_DATA)
        └─ ESP32 判断漂移 ≥1s 则采用 STM32 时间
```

### 7.3 OLED 数据流
```
SystemMonitor.getStatus() ──→ free_heap
WiFi.status()              ──→ ON/OFF
bluetooth_is_connected()   ──→ CONN/ADV/OFF
isTimeSynced() + getLocalTime() ──→ D:MM-DD T:HH:MM:SS
3D 旋转角计算               ──→ 立方体线框
```

### 7.4 UART 心跳状态流
```
STM32 ──心跳(0x01)──→ ESP32 ──ACK(0x00 0x00)──→ STM32
                     ↓
            3秒内无数据 → Uart_Connected_Flag=0

```
### 7.5 HSPI 数据流（连续就绪模式）
```
上层模块 ──hspi_slave_send(data, len)──→ TX 队列 (256 槽位, 入队微等 2ms)
  │                                     RX 队列 (5 槽位) ←── hspi_slave_recv()
  │
  └──→ hspi_slave_task (FreeRTOS 任务, 优先级 5, Core 0)
         │
         ├─ [循环开始] 取 TX 队列 (100ms)
         │    ├─ 有数据 → 拷贝到 tx_buf
         │    └─ 无数据 → 排队空事务（tx_buf=最后有效数据 s_last_tx_buf, rx_buf 新分配）
         │                 100ms 短超时等待主机时钟，收到数据后分发+日志
         │
         ├─ 排队 SPI 事务（立即，0 超时）
         ├─ 等待 STM32 完成 (5000ms / 空事务 100ms 超时)
         │    ├─ 成功 → hspi_dispatch_rx_data()
         │    │    ├─ [可选] 帧校验 → 丢弃无效帧
         │    │    ├─ 实时回调 s_rx_callback
         │    │    └─ 入 RX 队列
         │    └─ 超时 → 重建 SPI 驱动（安全释放 DMA 缓冲区）
         │
         └─ 回到循环开始（无间隙，始终有事务就绪）
```

**关键改进**:
- **TX 队列 5→256 槽**: 应对 iPhone 传感器高频数据写入；入队先微等 2ms，仍满则丢弃最旧数据包（最新数据最有价值）
- **空事务接收**: 无 TX 数据时排队空事务（`tx_buf = s_last_tx_buf` 最后有效数据、`rx_buf` 新分配），避免 STM32 轮询读到全零；空事务 100ms 短超时，每 50 次超时打印空闲诊断日志

**帧校验**（`HSPI_FRAME_CHECK_ENABLE=1`）:
- STM32 发送帧格式: `[magic:0xAA55][len:uint16][payload N bytes][XOR checksum]`
- ESP32 验证通过后剥离帧头，仅分发 payload
- 默认关闭（`=0`），与旧固件兼容

**接收分发**: 回调 + RX 队列两路可并存

### 7.6 iPhone 传感器配对流 + 数据转发
```
手机APP ──BLE──→ ESP32
  cTW8                   ──→ SensorPair 任务激活 3 分钟窗口
  cTW9-{"ip":"192.168.x.x","port":5678} ──→ 校验窗口 → NVS 持久化 → 同时保存 mdns_access
  mdns_access_start()    ──→ MdnsAccess 任务 mDNS 解析 → HTTP GET /search
  iphone_sensor_start()  ──→ UDP 接收任务开始监听
  iPhone SensorStream ──UDP:5678──→ iphone_sensor.cpp (iPhoneSensor 任务)
                                        ↓
iPhone SensorStream ──UDP:61913──→ mdns_gr_udp 任务 ──┘
                                        ↓
                               iphone_sensor_share_feed()
                                   ├─ 70B → hspi_send_raw() [S][R] 前缀 + 60Hz 限频 → hspi_slave_send() → HSPI → STM32
                                   └─ 84B → mqtt_sensor_feed() → MqttSensor → esp32/{mac}/sensors
```

---

## 8. 已修复问题

| 问题 | 位置 | 修复说明 |
|------|------|---------|
| cTW5/cTW7 任务竞态冲突 | pair_mode.cpp / repair_mode.cpp | 添加 `g_netTaskSuperseded` 协作式取消标志，旧任务在状态机循环和长操作中检测后自行退出 |
| cTW7 无条件启动 MQTT 监听 | repair_mode.cpp | 改为条件化：仅在 `mqtt_cmd_is_initialized()`=false 且有凭证时启动 |
| MQTT 断线重试 | mqtt_command.cpp | 现由 ESP-MQTT 内建自动重连处理（默认 10s 间隔，`cfg.session.keepalive=15s`），应用层不再维护退避状态机；历史的 5s 指数退避实现已随 PubSubClient 时代代码一并移除 |
| 缺少 MQTT 热重启机制 | mqtt_command.cpp | 新增 `mqtt_cmd_reinit()` 和 `mqtt_cmd_is_initialized()` |
| cTW7 临时 MQTT 测试浪费资源 | repair_mode.cpp | 监听已运行时跳过临时连接测试 |
| BLE 多包接收缓冲区溢出风险 | bluetooth_se.cpp | 添加 **20KB** 上限安全保护（`onWrite` 内 `MAX_DATA_SIZE`），超过自动丢弃 |
| BLE 日志刷屏 | bluetooth_se.cpp | 有效日志限频 3s，错误日志限频 5s |
| NTP UDP 悬空指针（WiFi 关射频时） | repair_mode.cpp / time.cpp | cTW7 关闭 WiFi 前调用 `ntp_stop_udp()` 安全释放 UDP |
| ESP-IDF 与 Arduino WiFi 并发访问 | wifi_connect_1.cpp | WiFi 状态改由 esp_event 回调统一维护（事件回调为权威），`wifi1_*` 内部先复位状态再交回事件驱动；注意 cTW1/cTW3 仍会在 BLE 任务（Core 1）直接调用 `wifi1_wake()`/`wifi1_force_off()`，并非单核串行 |
| MQTT Broker localhost 地址不可达 | pair_mode.cpp / mqtt_command.cpp | broker 含 localhost/127.0.0.1 时运行时替换为配网服务器地址 |
| cTW7 跳过 WiFi 重连（已连且时间已同步） | repair_mode.cpp | 检查凭证一致 + WiFi 已连 + 时间已同步 → 跳过重连 |
| 电压监测 ADC 引脚未连接误触发 | votlage_monitor.cpp | 添加 `ADC_RAW_VALID_MIN` 检测，原始值极低时跳过检测 |
| 电压监测日志刷屏 | votlage_monitor.cpp | 正常电压每 5s 打印一次，引脚未连接每 10s 打印一次 |
| cTW5 支持 CSV 格式 | pair_mode.cpp | 除 JSON 外支持 `cTW5-admin,849063` 逗号分隔输入 |
| cTW4 支持 `=` 替代 `:` | pair_mode.cpp | 兼容 Android 端非标 JSON（`=` 替换为 `:`） |
| cTW5/cTW7 MQTT 测试互斥锁缺失 | pair_mode.cpp / repair_mode.cpp | 临时 MQTT 连接使用独立栈变量 WiFiClient，不与保活任务共享 |
| OLED 屏幕显示时间区域优化 | screendisplay.cpp | 调整显示布局，时间日期放在监控信息底部 |
| WiFi 凭证 NVS 持久化 | nvs_saved.cpp | 新增 `pair_wifi_nvs_save/load()`，命名空间 `wifi_creds`；修复 BLE 回调中直接存 NVS 导致崩溃的隐患 |
| mDNS 双模块并发 init 竞态 | ser_mdns.cpp / mdns_gr.cpp | 引入 `g_mdns_initialized` 全局标志，`mdns_gr` 检测到已 init 则跳过，避免 `ESP_ERR_NO_MEM` + 悬空指针 |
| mDNS 网口绑定缺失 | ser_mdns.cpp / mdns_gr.cpp | 新增 `ser_mdns_attach_netif()`/`mdns_gr_attach_netif()`，每次 init 后显式绑定 STA 网口并发送 IPv4 公告 |
| ser_mdns 状态机修复 + WiFi.status() 回退 | ser_mdns.cpp | 改用 `is_network_ready()` 双保险检测（`g_networkStatus` + `WiFi.status()`）；断网时 `stop_mdns_service()` 完整释放资源；`READ_NET_STATUS()` 宏强制 volatile 读取；关键日志从 `ESP_LOGI` 改为 `Serial.printf` |
| MQTT 传感器上报链路 | mqtt_command.cpp / iphone_sensor_share.cpp | 新增 `mqtt_sensor_feed()` + `MqttSensor` 任务（队列深度 1、只保最新帧、1s 心跳帧），发布至 `esp32/{mac}/sensors` |
| 84B 传感器包时钟戳剥离 | iphone_sensor_share.cpp | 下发 HSPI 前剥离 `imu_timestamp_ns`/`gps_timestamp_ns`（84B→70B），时钟由服务器侧统一处理 |

## 9. TODO 与已知问题

| 问题 | 位置 | 说明 |
|------|------|------|
| 蓝牙弱信号/中途丢包 | bluetooth_se.cpp:213 | 断连后已自动 `startAdvertising()`，但弱信号重连与分包丢包未处理（代码 `//TODO`） |
| WiFi 断连重连提示 | wifi_connect.cpp:222 | 旧版 `//TODO`（主入口 wifi1 已由事件日志覆盖，提示文案仍可完善） |
| CPU 使用率监控 | system_mon.cpp | `calculateCPUUsage()` 未完整实现，始终返回 0 |
| AP 模式暂停维护 | ap_mode.cpp / main.cpp | AP 模式代码已注释，功能停用 |
| cTI1 已禁用 | bluetooth_se_do.cpp | IO 测试指令因端口冲突被阻塞 |
| UART 协议 payload 较小 | io_protocol.c | 最大 59 字节，大数据场景需扩展 |
| 电压监测未启用 | votlage_monitor.cpp | `startVoltageMonitor()` 在 `main.cpp` 中被注释，当前未激活 |
| iPhone 传感器数据应用层未解析 | iphone_sensor.cpp | UDP 任务只把整包交给 `iphone_sensor_share_feed()`：70B 下发 HSPI + 84B 上报 MQTT，应用层不解析字段（解析在服务器侧） |
| HSPI RX 回调队列可并存 | hspi_tran.c | 回调 + RX 队列两路分发，调用方需注意不要在回调中阻塞 |
| MoveCtrlTask 优雅退出 | move_control.cpp | 任务循环使用 100ms 超时代替永久阻塞，但未实现停止标志；可通过 s_move_task + 标志位实现 `move_control_stop()` |
| OLED 显示未启用 | main.cpp / screendisplay.cpp | 受 `START_SCREEN_MODE=0`（`include/drivers.h`）编译期关闭，非代码注释；当前无屏幕输出（曾疑 I²C 端口虚接） |
| MdnsAccess 无任务时无 idle 处理 | give_ip.cpp | 任务完成后自删除，未持久监听；需外部周期性调用 `mdns_access_start()` 重触发 |
| HSPI TX 队列满丢弃旧数据 | hspi_tran.c | TX 队列已从 5→256 槽，入队先微等 2ms，仍满则丢弃最旧包；传感器高频数据流下旧数据可安全丢弃 |
| 心跳 ACK 重复发送 | id_received_usart1.c:131-139 | 收到非 ACK 心跳时先无锁发一次 `io_SendPacket_Min`，随后又在互斥锁分支/else 分支再发一次，**实际会发出 2~3 个重复 ACK**（2026-10-03 核对时发现，待修复：删除第 131 行的无锁首发，仅保留互斥分支） |

## 10. 配置说明 (platformio.ini)

| 配置项 | 值 |
|--------|-----|
| 平台 | `espressif32` |
| 板型 | `esp32dev` |
| 框架 | `arduino` |
| 上传速率 | 921600 bps |
| 监控速率 | 115200 bps |
| 分区表 | `huge_app.csv`（`board_build.partitions`） |
| 优化级别 | `-Os`（`build_flags`，并 `-O2`/`-O3` 入 `build_unflags`） |
| 头文件搜索 | `-Iinclude -Ilib/mdns/include -Ilib/mdns/private_include -Ilib/mqtt/... -Ilib/net_connect/include` |
| 关键宏 | `-DCONFIG_MDNS_MAX_SERVICES=10`、`-DCONFIG_MDNS_TASK_STACK_SIZE=4096`、`-DCONFIG_LWIP_IPV4=1`、`-include esp_mqtt_compat.h`、`-D CORE_DEBUG_LEVEL=3` |

### lib_deps 依赖库

| 库名 | 版本 | 用途 |
|------|------|------|
| `adafruit/Adafruit GFX Library` | 未锁定（跟随仓库最新） | OLED 屏幕图形库 |
| `adafruit/Adafruit SSD1306` | 未锁定 | SSD1306 OLED 驱动 |
| `h2zero/NimBLE-Arduino` | 未锁定 | BLE 蓝牙协议栈 |
| `bblanchon/ArduinoJson` | `^7.2.2` | JSON 序列化/反序列化 |
| `knolleary/PubSubClient` | 未锁定 | 仅 cTW5/cTW7 **临时连通性测试**（常驻监听已用 ESP-MQTT） |

### 本地库 (`lib/`，随源码编译)

| 库 | 用途 | 备注 |
|----|------|------|
| `lib/mdns` | ESP-IDF mDNS 移植（`ser_mdns` / `mdns_gr` / `mdns_resolver` 依赖） | 带 `mdns_diagram.md`、`refactor_2025.md` 等文档 |
| `lib/mqtt` | 本地 **esp-mqtt** 版本（`mqtt_client.h`，非框架自带旧版） | 通过 `-include esp_mqtt_compat.h` 接入 |
| `lib/net_connect` | 事件驱动 WiFi 架构参考 | ⚠️ 因 Kconfig/`idf_component_register` 依赖**不参与编译**，仅被 `wifi_connect_1.cpp` 引用设计模式 |

---

### 新增模块文件清单

| 模块 | 文件 | 功能 |
|------|------|------|
| sensors | `iphone_sensor_pair.cpp` / `.h` | iPhone 传感器配对协议（cTW8/cTW9） |
| sensors | `iphone_sensor.cpp` / `.h` | iPhone 传感器 UDP 数据接收 |
| sensors | `iphone_sensor_share.cpp` | 传感器数据 HSPI 桥接转发 |
| sensors | `mdns_resolver.cpp` / `.h` | mDNS 主机名 → IPv4 地址解析 |
| sensors | `give_ip.cpp` | mDNS 自动发现 + HTTP GET `/search`（MdnsAccess 任务） |
| sensors | `fpu_test.cpp` | FPU 浮点运算性能测试 |
| io | `hspi_tran.c` / `hspi.h` | HSPI 高速 SPI 主从切换驱动 |
| io | `hspi_send.cpp` / `hspi_send.h` | HSPI 传感器数据封装（`[S][R]` 前缀 + 60Hz 限频） |
| io | `io_send_usart1.c` / `id_received_usart1.c` | STM32 UART 发送/接收与心跳监控 |
| connect | `wifi_connect_1.cpp` | 事件驱动 WiFi 连接与网络监控（当前主入口） |
| connect | `wifi_connect.cpp` | 旧版 WiFi 连接逻辑（保留兼容，不再作为主入口） |
| system | `nvs_saved.cpp` | NVS 持久化存储（MQTT/WiFi/传感器/mDNS 访问配置） |
| system | `move_control.cpp` | 运动控制指令队列、限频、UART 转发（MoveCtrlTask） |
| connect | `ser_mdns.cpp` | mDNS 服务广播管理（`_littlecar._tcp`，含网口绑定、双保险检测、竞态保护） |
| connect | `mdns_gr.cpp` | mDNS 传感器组域名广播（**文件位于 `sensors/`**，`_littlecar-sensor._tcp`，UDP socket 监听 61913） |
| connect | `mqtt_command.cpp` | ESP-MQTT 指令监听 + `MqttSensor` 传感器 JSON 上报 |
| test | `spi_test.cpp` | SPI 联调测试触发与验证（`HSPI_TEST_ENABLE=1` 才编译/创建任务） |

---

*文档版本：V1.9*
*最后更新：2026-10-03 全文核对代码后的勘误：WiFi 主入口改为 `wifi1_task`/`WiFi1Task`（事件驱动、栈 4096、500ms 轮询；10s/60s 互联网检测属已停用的 `wifi_connect.cpp`）；任务清单由 16 → 19（新增 `cTW7_Task`/`mdns_gr_udp`/`MqttSensor`）并补全条件创建任务；BLE 分包缓冲 80KB→20KB；HSPI TX 队列 32→256、事务超时 500ms→5000ms、空事务改发最后有效数据；NTP 超时 500ms→2000ms 且服务器为双备轮换；`START_SCREEN_MODE` 默认 0；`system_setup()` 末尾新增 `mqtt_cmd_init()`；新增 MQTT 传感器上报链路与 84B→70B 剥离说明；修正 6.9/6.10 模块归属、重复/错列的表格、platformio 依赖与本地库说明。*
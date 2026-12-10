# 项目分析文档：STM32F407VET6 嵌入式系统

> **生成时间**：2026-05-08（2026-10-11 更新：新增 fp_calc / INA226 模块；motor 拆分为 motorA/motorB 独立控制 + FreeRTOS 命令队列）  
> **增量更新**：2026-10-18（计算拆分至 `include/calc/` + native 单测、motor_test 单电机链路、EEPROM 缓冲写、sd_lock 会话锁简化、目录结构对齐实际文件）
> **增量更新**：2026-11-02（近 3 日 7 提交：控制算法 4 模块 + 指令下发层、SD 落卡句柄化与 62B 定长记录、CSV 随机脏数据注入/分类回放）
> **增量更新**：2026-11-15（252eb7e 起 6 提交：FPU 计算挂 FreeRTOS、霍尔测速/power_adc/sensor_loop 接入、PC4 电流检测不稳关闭、正式链路 OPEN_CTRL_MAIN 启用 + CMD_MOVE 超时松手保护）
> **硬件平台**：STM32F407VET6（ARM Cortex-M4F + FPU）  
> **软件框架**：PlatformIO + Arduino + FreeRTOS  
> **IDE 支持**：VS Code

---

## 1. 项目目录结构

```
stm32/
├── include/
│   ├── FreeRTOSConfig.h              # FreeRTOS 内核配置
│   ├── FreeRTOS.h                    # FreeRTOS 头文件封装
│   ├── FATFS/
│   │   ├── storage.h                  # 底层存储设备 API 声明（MMC_disk_* 等）
│   │   ├── sdio_sd.h                  # SDIO/SD 卡底层驱动声明
│   │   ├── sd_storage.h               # SD 卡文件读写封装（FatFs）
│   │   └── detect_sd.h                # SD 卡就绪探测 + 阻断状态
│   ├── usb/
│   │   ├── sd_bus.h                   # SDIO 总线互斥（固件写卡 vs USB MSC 读卡）
│   │   ├── sd_lock.h                  # USB 会话锁 + 62B 落卡记录结构 + RAM 缓冲/常开句柄
│   │   ├── usb_msc.h                  # MSC 端口胶合（存储回调 + hw_start/启动任务）
│   │   ├── usbd_msc.h                 # STM32Cube USB 设备 MSC 类接口 + BOT 句柄
│   │   ├── usbd_msc_bot.h             # BOT（Bulk-Only Transport）协议状态机
│   │   ├── usbd_msc_scsi.h            # SCSI 命令处理接口
│   │   └── usbd_msc_data.h            # SCSI 标准数据表（Inquiry/VPD/模式页）
│   ├── calc/                         # 纯 C 计算模块（不依赖 HAL/Arduino/FreeRTOS，2026-10-18 拆分）
│   │   ├── calc_guard.h              # 公共守卫：有限性 / 限幅 / 斜率限制 / 符号
│   │   ├── fp_calc.h                 # 计算总入口 + FpCalcOut_t（`FP_CALC_ENABLE`=OPEN_CALC_FP；FreeRTOS 包裹 fp_task_start/stop）
│   │   ├── attitude_calc.h           # 四元数归一化 / 欧拉角 / Mahony 单步
│   │   ├── battery_calc.h            # 三路 INA226 库仑计 / 自适应采样间隔
│   │   ├── motion_calc.h             # 霍尔计数→线速度、差速/转向混控
│   │   ├── pid_calc.h                # PID（微分先行 / 抗饱和 / 限幅）
│   │   ├── geo_calc.h                # Haversine 球面距离
│   │   ├── vehicle_model.h           # 车辆模型（指令/执行器/故障注入/轮速回算/齿条转向）
│   │   ├── csv_replay.h              # CSV 数据集回放（分块 feed/时区/脏数据计数，仅主机侧）
│   │   ├── abs_brake.h               # ABS 点刹 + 反向切换状态机（2026-11-01）
│   │   ├── wheel_speed_calc.h        # 霍尔轮速估计 + 一维卡尔曼（2026-11-02）
│   │   ├── speed_pi_calc.h           # 轮速环增量式 PI（CMSIS-DSP arm_pid_f32 内核）
│   │   ├── stability_calc.h          # 车身稳定 trim + 堵转保护
│   │   └── hall_speed_calc.h         # 霍尔方波测速：边沿→周期→转速→带符号线速度（2026-11-08，纯 C）
│   ├── io.h                          # UART/IO 通信层头文件（含 CMD_MOVE、g_last_move_cmd_tick 等）
│   ├── sensor_loop.h                 # 临时传感器入口（静态任务 2ms 轮询，2026-11-08）
│   ├── sensors/
│   │   ├── hall_sensor.h             # PD10/PD11 编码器 A/B 正交（四倍频、827.2 边沿/轮圈）
│   │   └── power_adc.h               # PC4/ADC1_IN14 驱动电流检测（100 mV/A，默认关闭）
│   ├── spi.h                         # SPI2 + DMA 驱动头文件（含 SPI 传感器帧定义，传感器拆解结构体亦在此）
│   ├── motor_test.h                  # 电机测试开关 + 事件入口（CMD_MOVE → motorA）
│   ├── key.h                         # 按键驱动头文件
│   ├── led_pwm.h                     # LED + PWM 驱动头文件
│   ├── system.h                      # 系统诊断头文件
│   ├── timesync.h                    # 时间同步头文件
│   ├── probe_uart.h                  # UART 调试探针打印
│   ├── swo.h                         # SWO ITM 日志封装（`Log` / `SWO` 对象，Print 派生）
│   └── README                        #（空文件）
├── lib/
│   ├── FreeRTOS/                     # FreeRTOS 内核 V11.3.0 源码 +
│   │   ├── include/                  #     头文件
│   │   ├── portable/                 #     平台移植层
│   │   │   ├── GCC/ARM_CM4F/         #     → port.c, portmacro.h
│   │   │   └── MemMang/heap_4.c      #     → 堆管理器
│   │   └── tasks.c / queue.c / timers.c / ...
│   ├── FATFS/                        # ChaN FatFs 源码（library.json 声明 srcDir=source）
│   │   ├── library.json
│   │   └── source/                     # ff.c / ff.h / ffconf.h / diskio.c / ffsystem.c
│   ├── bak/                         # 本地 CMSIS/CMSIS-DSP 备份（gitignore，lib_ignore 不参与构建）
│   └── README
├── src/
│   ├── main.cpp                      # 应用程序入口：setup() + loop()
│   ├── freertos_tick_hook.c          # osSystickHandler 滴答钩子 + 静态 idle/timer 任务内存
│   ├── swo/
│   │   └── swo.cpp                   # TPIU/ITM 寄存器直配 + Log 打印实现（SWO 1MHz）
│   └── fuction/
│       ├── time/
│       │   ├── rtc_init.cpp          # RTC 硬件初始化 + Unix 时间戳读写（LSE/LSI 回退）
│       │   ├── timeshow.cpp          # RTC 时间显示（FreeRTOS 任务）
│       │   └── timesync.cpp          # 时间同步协议
│       ├── system/
│       │   └── detect_tim.cpp        # 定时器时钟使能检测
│       ├── light/
│       │   ├── light-blink.cpp       # LED 闪烁逻辑（正常/快速/诊断）
│       │   └── light-pwm.c           # PWM + DMA 呼吸灯驱动
│       ├── key/
│       │   └── key.c                 # 按键扫描及消抖
│       ├── calculate/
│       │   ├── fp_calc.cpp           # 计算薄胶水：读 g_spi_sensor/g_uart_move → 调 calc 模块 → 写 g_fp_out
│       │   ├── attitude_calc.c       # 姿态：四元数归一化/欧拉角/Mahony（顺序固定 x,y,z,w）
│       │   ├── battery_calc.c        # 电池：三路电压/电流库仑计 + 自适应采样间隔
│       │   ├── motion_calc.c         # 运动学：计数→速度、差速/转向混控
│       │   ├── pid_calc.c            # PID：微分先行 + 条件积分抗饱和
│       │   ├── geo_calc.c            # GPS：Haversine 距离
│       │   ├── vehicle_model.c       # 车辆模型（执行器/故障注入/轮速回算/齿条转向）
│       │   ├── csv_replay.c          # CSV 回放解析（仅主机侧，固件 build_src_filter 排除）
│       │   ├── abs_brake.c           # ABS 点刹 + 反向切换（2026-11-01）
│       │   ├── wheel_speed_calc.c    # 霍尔轮速 + 一维卡尔曼（2026-11-02）
│       │   ├── speed_pi_calc.c       # 轮速环增量式 PI（ARM 侧 arm_pid_f32 内联）
│       │   ├── stability_calc.c      # 车身稳定 trim + 堵转保护
│       │   └── hall/
│       │       └── hall_speed_calc.c # 霍尔测速纯 C 实现（超时归零/限幅/回绕安全，2026-11-08）
│       ├── control/
│       │   ├── uart_control.cpp      # UART 移动控制指令拆解（CMD_MOVE → 全局变量）
│       │   ├── motor/
│       │       ├── motor_common.h   # 电机公共定义（MotorCmd_t/MotorStatus_t/共享硬件接口）
│       │       ├── motorA.h/.c      # motorA（左电机）独立控制（PD12 方向 + PD14 TIM4_CH3 PWM + 任务/队列）
│       │       ├── motorB.h/.c      # motorB（右电机）独立控制（PD13 方向 + PD15 TIM4_CH4 PWM + 任务/队列）
│       │       ├── motor.c.bak/.h.bak # 旧单文件实现备份（已弃用）
│       │       └── motorcontrol.c   # 正式链路 10ms mctl 任务：fp_update → ABS/稳定/差速 → duty_l/r（OPEN_CTRL_MAIN）
│       │   └── motion/
│       │       ├── cmd_motion_control.h  # 指令下发层接口（4 字段 → 左右占空，2026-11-15 已接入主流程）
│       │       └── cmd_motion_control.c  # ABS → 稳定/堵转 → 速度 PI → 差速混控（纯 C，native 可测）
│       ├── loop/
│       │   └── sensor_loop.cpp       # 传感器任务入口（2ms 轮询 hall/power_adc，当前注释未启动）
│       ├── sensors/
│       │   ├── get_spi.cpp           # SPI 传感器数据拆解（前缀验证 + 全局赋值）
│       │   ├── imu_sensor.c          #（空占位文件）
│       │   ├── hall/
│       │   │   └── hall_sensor.cpp   # 霍尔 A/B 双边沿中断 + 中断只记时间戳、轮询算速度（2026-11-08）
│       │   └── power/
│       │       ├── INA226.h          # INA226 功率/电流监测接口（HAL 硬件 I2C1）
│       │       ├── INA226.c          # INA226 实现（I2C1 PB8/PB9，地址 0x40，校准 CAL=0x03C5）
│       │       ├── power_adc.h       # PC4/ADC1_IN14 电流检测接口（12bit，2026-11-08）
│       │       └── power_adc.cpp     # 64 次块采样平均 + CR2 自校准 + VREFINT 测 VDDA（读数不稳已关）
│       ├── test/
│       │   ├── spi_test.cpp          # SPI 回环自测任务
│       │   └── motor_test.cpp        # 单电机事件驱动测试（speed_y → motorA）
│       └── io/
│           ├── protocol.c            # 串口协议打包/解包（状态机）
│           ├── stroage/
│           │   ├── sdio_sd.c          # SDIO + diskio 底层实现（MMC_disk_*）
│           │   ├── detect_sd.c        # SD 卡就绪探测 + 全局阻断
│           │   ├── sd_read.cpp        # FatFs 只读封装
│           │   ├── sd_write.cpp       # FatFs 只写封装
│           │   └── sd_test.cpp        # FatFs 挂载/卸载 + 读写自测
│           ├── spi/
│           │   ├── spi.c             # SPI2 + DMA 驱动实现（链路状态机）
│           │   ├── spi_received.cpp   # SPI 60Hz 轮询接收 + 日志抽样任务
│           │   └── spi_send.cpp       # SPI_SendData 便捷发送 API
│           ├── usb/
│           │   ├── sd_bus.c            # SDIO 总线二值信号量（任务/ISR 双路径）
│           │   ├── sd_lock.cpp         # 会话锁 + RAM 缓冲/常开句柄落卡（LOG.BIN / LOG.TMP 分流）
│           │   ├── fatfs_time.cpp      # FatFs get_fattime（RTC Unix 时间戳换算）
│           │   ├── usb_msc.c           # MSC 存储回调（只读）+ USBD_Init/Start
│           │   ├── usb_msc_task.cpp    # usb_msc 启动任务（查卡→启 MSC→200ms 监控 + 1s 落 62B 记录）
│           │   ├── usbd_msc.c          # STM32Cube USB 设备 MSC 类（描述符/端点/接口）
│           │   ├── usbd_msc_bot.c      # BOT 状态机（CBW/CSW 收发与恢复）
│           │   ├── usbd_msc_scsi.c     # SCSI 命令处理（READ CAPACITY/READ10/WRITE10…）
│           │   └── usbd_msc_data.c     # SCSI 标准数据表
│           └── usart1/
│               ├── usart1_io.c           # USART1 DMA 底层驱动
│               ├── usart1_io_send.cpp    # 高级发送 API
│               ├── usart_io_received.cpp # 接收处理 + 报文分发
│               └── probe_uart.cpp        # UART 调试探针（收发 hex 打印）
├── test/
│   ├── README                        # 模块→用例映射表与运行说明
│   ├── test_calc_attitude/           # 姿态：零/NaN 四元数、dt=0、Mahony 修正方向
│   ├── test_calc_battery/            # 电池：NaN/Inf、单路归零、电压塌陷、容量钳位
│   ├── test_calc_motion/             # 运动学：dt=0、计数跳变、混控饱和
│   ├── test_calc_pid/                # PID：微分先行、抗饱和、限幅、dt<=0
│   ├── test_calc_geo/                # GPS：同点、正北/正东、对跖点、纬度越界
│   ├── test_calc_vehicle/            # 车辆模型：圆环闭合、阿克曼内外轮、故障降级、速度闭环
│   ├── test_calc_dataset/            # python-pan CSV 数据集回放：真实录制文件分块增量喂入、脏行/截断/时区
│   ├── test_calc_abs/                # ABS 点刹：反向触发、频率/占空映射、衰减、超时、确认直通（2026-11-01）
│   ├── test_calc_control/            # 控制链：卡尔曼轮速、PI 限幅死区、稳定门控、堵转、指令层接管（2026-11-02）
│   ├── test_calc_hall/               # 霍尔测速：首边沿起算、周期→速度、反向、限幅、超时归零（2026-11-08）
│   └── test_calc_edge/               # 跨模块压力：伪随机 NaN/Inf/极大值注入
├── docs/
│   └── PROJECT_ANALYSIS.md           # 项目分析文档（本文档）
└── platformio.ini                    # 构建配置
```

---

## 2. 架构概述

系统采用**分层架构**，应用层由 FreeRTOS 任务驱动：

| 层次             | 说明                                             |
|------------------|--------------------------------------------------|
| **应用层**（`main.cpp`）  | 系统初始化 + 任务创建 + 启动调度器         |
| **服务层**（`time/`, `io/`） | 时间同步、时间显示、UART 协议处理       |
| **驱动层**（`light/`, `key/`） | 针对 LED（PWM/GPIO）和按键输入的硬件抽象 |
| **计算层**（`include/calc/` + `control/motion/`） | 纯 C 计算模块（姿态/PID/运动/电池/GPS/车辆模型/CSV 回放 + ABS/稳定/轮速 PI 控制），可主机侧单测 |
| **操作系统**（FreeRTOS）   | 任务调度（IO 接收/心跳/LED）             |
| **HAL 层**（STM32 HAL）   | 芯片级硬件抽象，由 STM32Cube 提供         |

### 通信流程

```
PC / 主机  ←→  USART1 (DMA)  ←→  io.c/h  ←→  协议（状态机）  ←→  分发  ←→  业务逻辑
                                               ↑                            |
                                               └────── 心跳（1s 节流）──────┘

```
### SPI2 外设

```
MCU (SPI2 主机)  ←→  SPI 从设备
  ├── PB12 (NSS 硬件片选)
  ├── PB13 (SCK)
  ├── PB14 (MISO)
  └── PB15 (MOSI)
  └── DMA1: Stream4 (TX) / Stream3 (RX) + Channel0
```

---

### 3.7 DMA 资源分配

所有 DMA 通道均使用 **不同 Stream**，无冲突：

| DMA 控制器 | Stream | Channel | 外设         | 方向            | 模式     | 驱动文件              |
|------------|--------|---------|--------------|-----------------|----------|-----------------------|
| DMA1       | Stream1| CH7     | TIM6_UP → TIM3_CCR1 | M2P (呼吸灯) | CIRCULAR | `light-pwm.c`         |
| DMA1       | Stream3| CH0     | SPI2_RX      | P2M            | NORMAL   | `spi/spi.c`           |
| DMA1       | Stream4| CH0     | SPI2_TX      | M2P            | NORMAL   | `spi/spi.c`           |
| DMA2       | Stream2| CH4     | USART1_RX    | P2M            | CIRCULAR | `usart1/usart1_io.c`  |
| DMA2       | Stream7| CH4     | USART1_TX    | M2P            | NORMAL   | `usart1/usart1_io.c`  |

> **SDIO** 使用轮询模式（无 DMA），不占用 DMA 资源。

---

## 3. 关键定义与常量

### 3.1 引脚映射

| 信号     | 引脚  | 端口   | 功能                    |
|----------|-------|--------|------------------------|
| LED0     | PA6   | GPIOA  | PWM 输出（TIM3_CH1）   |
| LED1     | PA7   | GPIOA  | GPIO 推挽输出          |
| KEY_K0   | PE3   | GPIOE  | 输入（内部上拉）       |
| MOTOR_PWM| PD14  | GPIOD  | AF2，电机 A PWM（TIM4_CH3，21kHz） |
| MOTOR_PWM_B| PD15 | GPIOD | AF2，电机 B PWM（TIM4_CH4，21kHz） |
| MOTOR_DIRA| PD12 | GPIOD  | GPIO 推挽，方向脚（正转=1） |
| MOTOR_DIRB| PD13 | GPIOD  | GPIO 推挽，方向脚（反转=1） |
| MOTOR_ADC| PC4   | GPIOC  | 模拟输入（ADC1_IN14，预留测量；2026-11-08 修正原 IN15 笔误） |
| I2C1_SCL | PB8   | GPIOB  | AF4，INA226 时钟（开漏+上拉） |
| I2C1_SDA | PB9   | GPIOB  | AF4，INA226 数据（开漏+上拉） |
| USART1_TX| PA9   | GPIOA  | AF7，UART 发送         |
| USART1_RX| PA10  | GPIOA  | AF7，UART 接收         |
| SPI2_NSS | PB12  | GPIOB  | AF5，SPI2 硬件片选     |
| SPI2_SCK | PB13  | GPIOB  | AF5，SPI2 时钟         |
| SPI2_MISO| PB14  | GPIOB  | AF5，SPI2 主机输入     |
| SPI2_MOSI| PB15  | GPIOB  | AF5，SPI2 主机输出     |

### 3.2 协议帧格式

```
| AA | 55 | 数据长度 | 命令字 | 有效数据 (0~32B) | 校验和 |
| 1B | 1B |   1B    |  1B    |      0~32B      |   1B   |
```

- **校验和**：简单累加校验和（求和 & 0xFF），覆盖「数据长度 + 命令字 + 有效数据」
- **最大数据长度 MAX_DATA_LEN**：32 字节

### 3.3 命令定义

| 命令            | 代码   | 方向              | 说明                    |
|-----------------|--------|-------------------|------------------------|
| `CMD_HEARTBEAT` | 0x01   | 双向              | 心跳包                  |
| `CMD_LED_CTRL`  | 0x02   | 主机 → 设备       | LED 控制（“呼吸包”：触发 LED1 慢闪） |
| `CMD_SENSOR`    | 0x03   | 设备 → 主机       | 传感器数据（预留）      |
| `CMD_TIME_REQ`  | 0x20   | 主机 → 设备       | 请求时间同步            |
| `CMD_TIME_DATA` | 0x21   | 双向              | 时间戳交换              |
| `CMD_MOVE`      | 0x22   | 主机 → 设备       | 移动控制指令（16B 载荷：speed/speed_x/speed_y/steering） |
| `CMD_SPI_TEST`  | 0x30   | 主机 → 设备       | 启动 SPI 回环自测        |
| `CMD_RESET`     | 0xFF   | 主机 → 设备       | 系统复位命令            |

### 3.4 LED 标识

```c
LED_ID_0 = 0  // PA6 – PWM LED（默认呼吸灯）
LED_ID_1 = 1  // PA7 – GPIO LED（诊断脉冲）
```

### 3.5 FreeRTOS 配置要点

| 参数                             | 值                  |
|----------------------------------|---------------------|
| `configCPU_CLOCK_HZ`             | SystemCoreClock     |
| `configTICK_RATE_HZ`             | 1000（1ms 滴答）    |
| `configTOTAL_HEAP_SIZE`          | 24 KB               |
| `configMAX_PRIORITIES`           | 10                  |
| `configMINIMAL_STACK_SIZE`       | 170 words ≈ 680 B   |
| `configSUPPORT_STATIC_ALLOCATION`| 1（启用）           |
| `configTIMER_TASK_STACK_DEPTH`   | 256 words ≈ 1 KB    |
| 抢占式调度                       | 启用                |
| 时间片轮转                       | 启用                |
| 互斥锁 / 信号量                  | 启用                |
| 软件定时器                       | 启用                |

### 3.6 `CMD_LED_CTRL`（LED 控制 / 呼吸包）补充

当前实现（见 `io_DispatchPacket()`）：

- **触发条件**：收到命令字 `CMD_LED_CTRL (0x02)`
- **设备行为**：调用 `triggerSlowBlink()`，使 LED1（PA7）进入 **慢闪模式**（1 秒翻转一次）
- **负载处理**：当前 **不解析 payload**（即 `length/data` 被忽略），仅用作“收到呼吸包/在线”的提示
- **与快闪的优先级**：若按键等导致 `param` 发生变化并触发快闪（3 秒），快闪结束后会恢复到触发前模式（通常为慢闪）

---

## 4. 函数参考 — 完整列表

### 4.1 主应用程序（`src/main.cpp`）

| 函数 / 变量             | 类型 / 签名                          | 说明                                   |
|-------------------------|--------------------------------------|----------------------------------------|
| `last_heartbeat_time`   | `uint32_t`                           | 上次发送心跳的时间戳                   |
| `heartbeat_payload[2]`  | `uint8_t[2]`                         | 心跳数据 `{0x01, 0x02}`               |
| `send_io_data()`        | `void`                               | 1s 节流发送心跳包（`io_SendPacket`）   |
| `vIoRxTask()`           | `static void(void*)`                  | FreeRTOS 任务：每 5ms 执行 `io_RxHandler()` |
| `vHeartbeatTask()`      | `static void(void*)`                  | FreeRTOS 任务：每 100ms 调用 `send_io_data()` |
| `vLedTask()`            | `static void(void*)`                  | FreeRTOS 任务：每 10ms 调用 `led_blink()` |
| `vSpiSendTask()`        | `void(void*)`                         | FreeRTOS 任务：阻塞在 `xSpiTxQueue` 上，收到请求后启动 SPI DMA 全双工传输 |
| `vSpiReceiveTask()`     | `void(void*)`                         | FreeRTOS 任务：后台轮询（200ms）打印链路状态变化 |
| `setup()`               | `void`                               | 初始化硬件（含 SPI2+DMA、RTC）、创建/启动各任务并启动调度器 |
| `loop()`                | `void`                               | 空（调度由 FreeRTOS 负责）            |

**`setup()` 初始化顺序**（`src/main.cpp`）：

```
Log.begin(1000000)       → SWO ITM 日志（1MHz，须与 launch.json swoFrequency 一致）
BSP_LED_Init()           → LED GPIO + PWM + 呼吸灯 DMA
Serial.begin(115200)     → USB CDC
probe_uart_init() + probe_uart_set_enable(true)  → UART 探针打印
IO_Init()                → USART1 + DMA
MX_DMA_Init()            → SPI2 DMA NVIC
MX_SPI2_Init()           → SPI2 + DMA + 信号量/队列
keyInit()                → 按键
MX_RTC_Init()            → RTC 硬件初始化
time_sync()              → 时间同步（从 EEPROM 恢复/默认）
静态任务: io_rx / hb / led / spi_tx / spi_rx（xTaskCreateStatic）
spi_received_start()     → 启动 SPI 60Hz 接收（spi_recv + spi_log + get_spi 任务）
fp_task_start()          → FPU 计算包裹任务（静态栈 1KB；OPEN_CTRL_MAIN=1 时自动让位，由 mctl 调 fp_update）
#if OPEN_CTRL_MAIN
motorcontrol_start()     → 正式链路 mctl 任务（10ms，静态栈，须在 uart_control_start 之前）
#endif
uart_control_start()     → 启动 UART 移动控制拆解任务
usb_msc_start_task()     → Type-C MSC 只读 U 盘任务（sd_lock_boot → usb_msc_hw_start → 200ms 监控）
// sensor_loop_start()    → 临时霍尔/电流传感器任务（6335226 起注释停用）
vTaskStartScheduler()
```

静态任务栈分配（`xTaskCreateStatic`）：

| 任务          | 栈大小（words） | 优先级 | 分配方式 |
|---------------|----------------|--------|----------|
| `io_rx`       | 256 (1 KB)     | 2      | 静态     |
| `hb`          | 256 (1 KB)     | 1      | 静态     |
| `led`         | 256 (1 KB)     | 1      | 静态     |
| `spi_tx`      | 256 (1 KB)     | 1      | 静态     |
| `spi_rx`      | 128 (512 B)    | 0      | 静态     |

动态任务（`xTaskCreate`，由各 `*_start()` 创建）：

| 任务          | 栈（words） | 优先级 | 创建者                         |
|---------------|-------------|--------|--------------------------------|
| `spi_recv`    | 512         | 1      | `spi_received_start()`         |
| `spi_log`     | 256         | 0      | `spi_received_start()`         |
| `get_spi`     | 512         | 1      | `get_spi_start()`（内部）      |
| `get_spi_log` | 512         | 0      | `get_spi_start()`（内部）      |
| `uart_ctrl`   | 512         | 1      | `uart_control_start()`         |
| `spi_test`    | 512         | 1      | `spi_test_start()`（按需）     |

### 4.2 时间同步与显示（`src/fuction/time/`）

#### `rtc_init.cpp`

| 函数名                   | 签名                                          | 说明                                                        |
|--------------------------|-----------------------------------------------|-------------------------------------------------------------|
| `MX_RTC_Init`            | `void(void)`                                  | RTC 硬件初始化：LSE→LSI 回退、备份域复位重试、验证时钟走时 |
| `RTC_GetUnixTimestamp`   | `uint32_t(void)`                              | 读 RTC 日历并换算为 Unix 时间戳（关中断防跨秒）             |
| `RTC_SetUnixTimestamp`   | `void(uint32_t)`                              | 将 Unix 时间戳写入 RTC 日历（含备份域 sentinel）            |

#### `timesync.cpp`

| 函数名                    | 签名                                                  | 说明                                     |
|---------------------------|-------------------------------------------------------|------------------------------------------|
| `TimeSync_Init`           | `void(uint32_t initial_timestamp)`                     | 设置基准时间戳并初始化参考滴答           |
| `TimeSync_SetLocalTimestamp` | `void(uint32_t timestamp)`                          | 设置本地时间戳（临界区保护）             |
| `TimeSync_GetLocalTimestamp` | `uint32_t(void)`                                      | 返回当前估算的本地时间戳                 |
| `TimeSync_NowTimestamp`   | `static uint32_t(void)`                                | 内部：计算 `基准时间 + 已过时间`         |
| `TimeSync_OnTimeRequest`  | `void(uint8_t mode)`                                   | 响应时间请求：发送 `T:时间戳` 数据包     |
| `TimeSync_OnTimeData`     | `void(uint32_t peer_timestamp)`                        | 设置本地时间并保存到 EEPROM              |
| `TimeSync_SaveToStorage`  | `void(void)`                                           | 将当前时间戳写入 EEPROM（带 CRC32）      |
| `TimeSync_LoadFromStorage`| `uint32_t(void)`                                       | 从 EEPROM 读取并校验时间戳               |
| `TimeSync_HasStoredTimestamp` | `bool(void)`                                      | 检查 EEPROM 中是否有有效时间戳           |
| `TimeSync_ClearStorage`   | `void(void)`                                           | 清除 EEPROM 中的时间戳记录               |
| `time_sync`               | `void(void)`                                           | 优先从 EEPROM 恢复；无效时用默认时间并启动显示任务 |

全局变量：
- `s_local_timestamp_base` – 基准 Unix 时间戳
- `s_local_base_tick_ms` – 上次更新时间戳时的 HAL 滴答数
静态函数：
- `crc32` – EEPROM 结构体校验（覆盖 magic + timestamp）
- `eeprom_write_struct` – 缓冲写：`eeprom_buffer_fill()` → 逐字节写缓冲 → 单次 `eeprom_buffer_flush()`。**2026-10-17 修复**：原 `EEPROM.put()` 每字节触发一次整块擦除+编程（约 200–400ms），12 字节需数秒；`TimeSync_SaveToStorage()` / `TimeSync_ClearStorage()` 均改走此函数

#### `timeshow.cpp`

| 函数名                         | 签名                                                                  | 说明                                          |
|--------------------------------|-----------------------------------------------------------------------|-----------------------------------------------|
| `is_leap_year`                 | `static bool(int year)`                                               | 闰年判断                                      |
| `epoch_to_datetime`            | `static void(uint32_t, int*,int*,int*,int*,int*,int*)`                | 将 Unix 时间戳转换为日期/时间字段              |
| `time_show_rtc_immediate`      | `static void(void)`                                                   | 将格式化后的本地时间打印到串口                  |
| `time_show_rtc`                | `void(void)`                                                          | 非阻塞 RTC 显示（基于 HAL 滴答轮询，当前未被 `loop()` 调用，属于死代码） |
| `TimeSync_StartShowTask`       | `bool(uint32_t, uint16_t, uint32_t)`                                  | 创建 FreeRTOS 任务（`TimeShowTask`）用于周期性显示 |
| `TimeShowTask`                 | `static void(void*)`                                                  | FreeRTOS 任务：每 `period_ms` 使用 `vTaskDelayUntil` 打印时间 |

### 4.3 系统诊断（`src/fuction/system/detect_tim.cpp`）

| 函数名              | 签名                                              | 说明                                        |
|---------------------|---------------------------------------------------|---------------------------------------------|
| `isTimerClockEnabled` | `static bool(volatile uint32_t*, uint32_t)`      | 检查指定定时器时钟位是否使能                |
| `printOneTimer`     | `static void(const char*, bool)`                   | 打印定时器名称和使能状态                   |
| `checkAPB1Timers`   | `static void(void)`                                | 检查 APB1 总线上的 TIM2–7、TIM12–14        |
| `checkAPB2Timers`   | `static void(void)`                                | 检查 APB2 总线上的 TIM1、TIM8–11           |
| `checkAllTimerClocks` | `void(void)`                                     | 打印全部 14 个通用定时器的时钟状态          |
| `loop_114514`       | `void(void)`                                       | 示例：每 5s 调用 `checkAllTimerClocks()`，这部分用于临时剩余时钟检测，其它无明显意义   |

### 4.4 LED 驱动（`src/fuction/light/`）

#### `light-blink.cpp`

| 函数名                       | 签名                                | 说明                                                  |
|------------------------------|--------------------------------------|-------------------------------------------------------|
| `triggerDiagPulse`           | `void(uint8_t pulse_count)`          | 在 LED1 上排队诊断脉冲（最多共 9 个，单次最多 3 个）  |
| `updateDiagPulse`            | `static void(void)`                  | 非阻塞脉冲时序：`ON=60ms, OFF=90ms`                  |
| `triggerFastBlink`           | `void(void)`                         | 启动快速闪烁模式（持续 3 秒，间隔 100ms），结束后恢复触发前模式 |
| `checkAndStartFastBlink`     | `void(void)`                         | 仅当 `param` 的“数值发生变化且非 0”时，触发/重启快闪  |
| `updateFastBlink`            | `void(void)`                         | 快闪更新：100ms 翻转；超时 3 秒后恢复上一模式并将 `param` 清零 |
| `triggerSlowBlink`           | `void(void)`                         | 触发慢闪模式（1 秒翻转一次），主要由 `CMD_LED_CTRL` 或重连触发 |
| `updateSlowBlink`            | `void(void)`                         | 慢闪更新：1 秒翻转一次                                 |
| `led_setDisconnected`        | `void(void)`                         | 断开连接时调用：停止慢闪/快闪，LED 熄灭等待重连        |
| `normalBlink`                | `void(void)`                         | 普通 1s 翻转闪烁（当前通过 `while(0)` 禁用）           |
| `led_blink1`                 | `void(void)`                         | 组合逻辑：按键扫描、诊断脉冲、参数触发快闪、慢闪/普通闪烁 |
| `vLedBlinkTask`              | `static void(void*)`                 | 备用 FreeRTOS 任务（10ms 周期）调用 `led_blink1()`（当前未在主流程创建） |
| `led_blink`                  | `void(void)`                         | 供 `vLedTask()` 调用：每 10ms 轮询一次 `led_blink1()`（基于 HAL 滴答） |

| 全局/静态变量 | 类型                  | 说明                               |
|--------------|-----------------------|------------------------------------|
| `param`      | `volatile uint8_t`    | 共享参数：按键按下置 1；快闪结束后清零；以“数值变化”触发快闪 |
| `blinkMode`  | `static BlinkMode`    | `MODE_NORMAL`（断连/熄灭）、`MODE_SLOW`（慢闪）、`MODE_FAST`（快闪） |

#### `light-pwm.c`

| 函数名               | 签名                      | 说明                                              |
|----------------------|---------------------------|---------------------------------------------------|
| `BSP_LED_Init`       | `void(void)`              | LED 硬件完整初始化：GPIO PA6/PA7 + TIM3 PWM + TIM6+DMA 呼吸灯 |
| `BSP_LED_SetState`   | `void(LED_ID_t, uint8_t)` | 设置 LED 状态：ID0（PWM）把呼吸 DMA 停止并切到手动开/关；ID1 为 GPIO 写入 |
| `BSP_LED_ErrorTrap`  | `static void(void)`       | 初始化错误时进入无限循环                           |

PWM/DMA 细节：
- **TIM3**：84MHz / 84 = 1MHz → 周期 1000 → 1kHz PWM
- **TIM6**：84MHz / 8400 = 10kHz → 周期 200 → 50Hz（20ms）DMA 触发
- **呼吸灯表**：100 条三角波条目，DMA 循环传输至 TIM3->CCR1

### 4.5 按键驱动（`src/fuction/key/key.c`）

| 函数名     | 签名            | 说明                                           |
|------------|-----------------|------------------------------------------------|
| `keyInit`  | `void(void)`    | 使能 GPIOE 时钟，配置 PE3 上拉输入             |
| `keyScan`  | `void(void)`    | 非阻塞扫描，50ms 消抖；下降沿设置 `param = 1` |

### 4.6 IO / 通信层（`src/fuction/io/`）

#### `protocol.c` – 协议状态机

| 函数名                  | 签名                                                   | 说明                                           |
|-------------------------|--------------------------------------------------------|------------------------------------------------|
| `Protocol_CalcChecksum` | `uint8_t(const uint8_t*, uint16_t)`                     | 简单累加校验和                                 |
| `Protocol_Pack`         | `void(uint8_t,uint8_t*,uint16_t,uint8_t*,uint16_t*)`   | 将命令 + 有效数据打包成帧到缓冲区              |
| `Protocol_ParseByte`    | `bool(uint8_t, Protocol_Packet_t*)`                    | 状态机解析：`IDLE→HEADER1→HEADER2→LEN→CMD→DATA→CHECKSUM` |

状态机变量（静态）：
- `rx_state`、`rx_buffer[32]`、`rx_index`、`rx_len_tmp`、`rx_checksum_calc`

#### `usart1/usart1_io.c` – 底层 USART1 + DMA 驱动

| 函数名                        | 签名                            | 说明                                             |
|-------------------------------|---------------------------------|--------------------------------------------------|
| `MX_USART1_UART_Init`         | `static void(void)`             | 初始化 Arduino-STM32 `serial_t` wrapper + USART1 + DMA RX/TX + NVIC，并启动 RX DMA |
| `IO_Init`                     | `void(void)`                    | 组合 GPIO + UART 初始化                          |
| `IO_Receive_Data`             | `bool(void)`                    | 返回 `rx_data_ready` 标志（当前流程未使用）       |
| `IO_Transmit_Data`            | `bool(uint8_t retry_max)`       | 兼容接口：将单字节投递到异步 TX 队列（缓冲区满时等待 1ms 重试，最多 `retry_max` 次；失败触发错误指示） |
| `IO_Transmit_Async`           | `IO_Status_t(const uint8_t*, uint16_t)` | 异步 DMA 发送：拷贝到 TX 环形缓冲并触发 DMA；立即返回，不阻塞任务 |
| `IO_HasNewData`               | `bool(void)`                    | 通过 DMA 读写指针比较判断是否有新数据             |
| `IO_GetRxData`                | `uint8_t(void)`                 | 从 DMA 循环缓冲区读取一个字节                    |
| `IO_SetTxData`                | `void(uint8_t)`                 | 将字节存入 `Uart_TxData`                         |
| `IO_FlushRxDmaBuffer`         | `void(void)`                    | 复位 RX 缓冲区和指针                             |
| `IO_FlushTxDmaBuffer`         | `void(void)`                    | 中止 UART 发送并清除数据                         |
| `io_MonitorBlink`             | `static void(void)`             | 错误指示：每 200ms 闪烁 3 个诊断脉冲             |
| `io_PositiveMonitorBlink`     | `static void(void)`             | 成功指示：每 80ms 闪烁 1 个诊断脉冲              |
| `DMA2_Stream2_IRQHandler`     | `void(void)`                    | RX DMA 中断（处理函数禁用 – 空）                   |
| `DMA2_Stream7_IRQHandler`     | `void(void)`                    | TX DMA 中断（调用 `HAL_DMA_IRQHandler`）          |
| `io_Uart1TxCallback`          | `static int(serial_t*)`         | TX 完成回调（由 Arduino core 的 HAL 回调链路触发）：回收已发字节并续传下一段 |
| `io_ErrorHandler`             | `static void(void)`             | 错误处理：置错误标志并在 5 秒后系统复位           |
| `io_IrqLock`                  | `static uint32_t(void)`         | 关中断并返回上一 Primask（临界区保护）              |
| `io_IrqUnlock`                | `static void(uint32_t)`         | 恢复之前的中断状态                                  |
| `io_Uart1Tx_KickDmaLocked`    | `static void(void)`             | 从 TX 环形缓冲取最长连续段启动 DMA 发送（已加锁态调用） |
| `io_Uart1CheckErrors`         | `static void(void)`             | 轮询 UART 硬件错误（ORE/FE/NE/PE），超阈值自动恢复 |
| `io_Uart1CheckTxStuck`        | `static bool(void)`             | 检测 TX DMA 是否卡死（2s 超时），卡死时触发恢复     |
| `io_Uart1Recover`             | `static void(void)`             | 强制恢复 UART1：中止收发 → 复位环形缓冲 → 重启 RX DMA |
| `io_Uart1RxCallback`          | `static void(serial_t*)`        | RX 完成回调（接收用 DMA 指针轮询，此回调为空）       |

| 全局变量               | 类型                       | 说明                        |
|------------------------|----------------------------|-----------------------------|
| `s_io_uart1`           | `static serial_t`          | USART1 的 Arduino-STM32 wrapper（框架 ISR/Callback 通过它安全回调） |
| `hdma_usart1_rx`       | `DMA_HandleTypeDef`        | DMA2 Stream2 用于 RX       |
| `hdma_usart1_tx`       | `DMA_HandleTypeDef`        | DMA2 Stream7 用于 TX       |
| `Uart_RxBuffer[64]`   | `volatile uint8_t[64]`     | DMA 循环 RX 缓冲区         |
| `Uart_RxData`          | `volatile uint8_t`         | 单字节 RX                  |
| `Uart_TxData`          | `volatile uint8_t`         | 单字节 TX                  |
| `Uart_Connected_Flag`  | `volatile uint8_t`         | 连接状态                    |
| `rx_read_ptr`          | `static volatile uint16_t` | 循环缓冲区读取索引          |
| `s_uart1_tx_ring[256]` | `static uint8_t[256]`      | TX 环形缓冲（异步 DMA 发送队列） |
| `s_uart1_tx_head/tail/count` | `static volatile uint16_t` | TX 环形缓冲写/读指针与当前字节数 |
| `s_uart1_tx_dma_active/s_uart1_tx_dma_len` | `static volatile bool/uint16_t` | 当前 DMA 发送状态与本次发送长度 |

#### `usart1/usart1_io_send.cpp` – 高级发送 API

| 函数名                  | 签名                                              | 说明                                                         |
|-------------------------|---------------------------------------------------|--------------------------------------------------------------|
| `io_SendBuffer`         | `IO_Status_t(const uint8_t*, uint16_t)`            | 异步发送：调用 `IO_Transmit_Async` 将数据投递到 TX 队列并立即返回（不等待 DMA 完成） |
| `io_SendPacket`         | `IO_Status_t(uint8_t, const uint8_t*, uint16_t)`   | 打包并发送完整协议数据包（断开时也允许发送心跳）             |
| `io_UpdateUartLinkState`| `void(void)`                                       | 若超过 `UART_LINK_TIMEOUT_MS`（3000ms）未收到数据则清除连接标志 |

| 全局变量             | 说明                           |
|----------------------|--------------------------------|
| `g_rx_packet`        | 最新接收到的协议数据包         |
| `g_last_rx_tick`     | 上次收到字节时的 HAL 滴答      |
| （无）               | TX 组帧缓冲为 `io_SendPacket()` 内部局部数组（`frame_buf[TX_BUFFER_SIZE]`），不使用全局忙标志 |

#### `usart1/probe_uart.cpp` – UART 调试探针

| 函数名                 | 签名                                     | 说明                                          |
|------------------------|------------------------------------------|-----------------------------------------------|
| `probe_uart_init`      | `void(void)`                             | 探针初始化（当前为空实现）                    |
| `probe_uart_set_enable`| `void(bool)`                             | 开关探针打印                                  |
| `probe_uart_is_enabled`| `bool(void)`                             | 查询探针是否启用                              |
| `probe_uart_rx_packet` | `void(uint8_t, uint8_t, const uint8_t*)` | 打印接收到的协议包（hex），心跳 ACK 特殊处理  |
| `probe_uart_tx_packet` | `void(uint8_t, uint8_t, const uint8_t*)` | 打印发送的协议包（hex），心跳特殊处理         |

> 由 `io_RxHandler()` / `io_SendPacket()` 调用，仅在 `probe_uart_set_enable(true)`（`main.cpp`）后生效。

#### `spi/spi.c` – SPI2 + DMA 驱动（双模式：主机接收 / 从机发送）

| 函数名                        | 签名                                              | 说明                                             |
|-------------------------------|---------------------------------------------------|--------------------------------------------------|
| `MX_DMA_Init`                 | `void(void)`                                      | 使能 DMA1 时钟，配置 SPI2 TX/RX 中断优先级       |
| `MX_SPI2_Init`                | `void(void)`                                      | 初始化 SPI2 默认主机模式，创建 DMA 信号量和发送队列 |
| `HAL_SPI_MspInit`             | `void(SPI_HandleTypeDef*)`                        | HAL 回调：配置 SPI2 GPIO (PB12-15) + DMA1 Stream4(TX) / Stream3(RX) |
| `HAL_SPI_TxCpltCallback`      | `void(SPI_HandleTypeDef*)`                        | DMA TX 完成中断：释放 `xSpiTxDmaSem`             |
| `HAL_SPI_RxCpltCallback`      | `void(SPI_HandleTypeDef*)`                        | DMA RX 完成中断：释放 `xSpiRxDmaSem`             |
| `SPI_SetRole`                 | `void(SpiRole_t)`                                 | 运行时切换 SPI 角色（master ↔ slave），仅角色变化时重初始化 |
| `vSpiSendTask`                | `void(void*)`                                     | FreeRTOS 任务：阻塞接收 `xSpiTxQueue` 请求 → 按 `req.role` 切换模式 → DMA 全双工传输 → 超时保护 → 回调通知接收数据；DOWN 时丢队列请求，冷却期满自动 `SPI_RequestRecovery()` 恢复 |
| `vSpiReceiveTask`             | `void(void*)`                                     | FreeRTOS 任务：后台轮询（200ms）打印链路状态（HEALTHY/DEGRADED/DOWN）变化 |
| `SPI_SendAsync`              | `SpiStatus_t(const SpiRequest_t*, TickType_t)`    | 异步入队请求（非阻塞/限时阻塞），队列满返回 `SPI_STATUS_ERR_QUEUE_FULL` |
| `SPI_SendData`               | `SpiStatus_t(const uint8_t*, uint16_t, SpiCallback_t)` | 便捷发送：以 MASTER_RX 角色发送数据（见 `spi_send.cpp`） |
| `SPI_GetLinkState`           | `SpiLinkState_t(void)`                            | 返回当前链路健康状态                 |
| `SPI_IsLinkHealthy`          | `bool(void)`                                      | 快捷判断链路是否为 `SPI_LINK_HEALTHY` |
| `SPI_RequestRecovery`        | `void(void)`                                      | 外部恢复：中止传输 → 清队列 → 完整重建外设 → 复位链路状态 |
| `HAL_SPI_MspDeInit`          | `void(SPI_HandleTypeDef*)`                        | HAL 回调：角色切换/恢复时释放 GPIO/DMA/时钟（修复 #3） |

**SpiRole_t 枚举**（`spi.h`）：

| 值 | 名称 | 说明 |
|---|------|------|
| 0 | `SPI_ROLE_MASTER_RX`（默认） | 主机接收：STM32 生成 SCK，MOSI 发 dummy，MISO 收数据 |
| 1 | `SPI_ROLE_SLAVE_TX` | 从机发送：STM32 为从机，外部主机驱动 SCK，本机通过 MISO 发数据 |

**SpiStatus_t 错误码**（`spi.h`）：

| 值 | 名称 | 说明 |
|---|------|------|
| 0 | `SPI_STATUS_OK` | 传输成功 |
| 1 | `SPI_STATUS_ERR_TIMEOUT` | 超时（从机无响应 / 主机未发起时钟）|
| 2 | `SPI_STATUS_ERR_DMA` | DMA 启动失败 |
| 3 | `SPI_STATUS_ERR_LINK_DOWN` | 链路已断开，请求被拒绝 |
| 4 | `SPI_STATUS_ERR_QUEUE_FULL` | 发送队列满，入队失败 |

**SpiLinkState_t 链路健康状态**（`spi.h`）：

| 值 | 名称 | 说明 |
|---|------|------|
| 0 | `SPI_LINK_HEALTHY` | 正常通信 |
| 1 | `SPI_LINK_DEGRADED` | 有失败，仍在重试 |
| 2 | `SPI_LINK_DOWN` | 连续失败 ≥3 次，停止重试，等待外部恢复 |

**SpiRequest_t 结构体**（`spi.h`）：

| 字段 | 类型 | 说明 |
|------|------|------|
| `tx_data` | `uint8_t[SPI_BUF_SIZE]` | 待发送数据（master RX 时可填 dummy 0x00/0xFF）|
| `len` | `uint16_t` | 传输字节数 |
| `role` | `SpiRole_t` | 本次传输的角色（在半双工下决定方向）|
| `rx_callback` | `SpiCallback_t` | 完成回调：`void callback(SpiStatus_t status, const uint8_t *rx_data, uint16_t len)` |
| `_rx_copy` | `uint8_t[SPI_BUF_SIZE]` | 内部：回调前将接收数据拷贝到此，避免 `spi_rx_buf` 被下个传输覆盖 |

> **注**：`SPI_BUF_SIZE = 1024`；`SPIRequest_t` 约 2058 B，SPI 任务需用 `static` 局部变量防栈溢出。
> **CS 片选**：PB12 由**软件 GPIO** 控制（`SPI_CS_GPIO_PORT/PIN`，非硬件 NSS），传输时拉低、完成后拉高，帧间保证释放。

**数据流**：

```
上层调用 → xQueueSend(xSpiTxQueue, &req)
  → vSpiSendTask 出队
  → 链路检查（DOWN 则拒绝）→ 长度校验
  → SPI_SetRole(req.role)   // 必要时切换主/从模式
  → memcpy 到 spi_tx_buf → CS 拉低 → ~1µs 建立时间 → HAL_SPI_TransmitReceive_DMA()
  → DMA1 Stream4(TX) + Stream3(RX) 同时传输 → CS 拉高释放
  → 等待 xSpiTxDmaSem / xSpiRxDmaSem（主机 1000ms / 从机 5000ms 超时）
  → 成功: spi_record_success() → req.rx_callback(SPI_STATUS_OK, _rx_copy, len)
  → 超时: spi_record_failure() → 从机自动重试；达阈值 SPI_LINK_DOWN → req.rx_callback(err, NULL, 0)
  （DOWN 且冷却期满时 vSpiSendTask 自动调用 SPI_RequestRecovery() 恢复）
```

#### `spi_send.cpp` – 便捷发送 API

| 函数名        | 签名                                                         | 说明                                                             |
|---------------|--------------------------------------------------------------|------------------------------------------------------------------|
| `SPI_SendData`| `SpiStatus_t(const uint8_t*, uint16_t, SpiCallback_t)`       | 以 `MASTER_RX` 角色发送指定数据，队列限时 100ms，通过 callback 返回接收结果 |

#### `spi_received.cpp` – SPI 60Hz 传感器接收

| 函数名                 | 签名                              | 说明                                                      |
|------------------------|-----------------------------------|-----------------------------------------------------------|
| `spi_received_callback`| `static void(SpiStatus_t, const uint8_t*, uint16_t)` | 完成回调：成功时调用 `spi_received_process()`           |
| `spi_received_process` | `static void(const uint8_t*, uint16_t)`               | 保存最新帧到共享区 + 触发 `get_spi_submit()` 拆解        |
| `spi_received_task`    | `static void(void*)`              | 60Hz(~62.5Hz) 轮询：构造 128B 帧 `ST<n> ...` → `SPI_SendAsync` 入队 |
| `spi_log_task`         | `static void(void*)`              | 日志抽样：每 500ms 检查，达到 60 帧才打印一次接收内容      |
| `spi_received_start`   | `void(void)`                      | 创建 `spi_recv` + `spi_log` 任务并调用 `get_spi_start()`    |
| `spi_received_stop`    | `void(void)`                      | 删除上述任务并调用 `get_spi_stop()`                          |

> 常量：`SPI_RECV_INTERVAL_MS=16`（~62.5Hz）、`SPI_RECV_LEN=128`、`SPI_LOG_SAMPLE_RATE=60`。

**调用示例**：

```c
// 主机接收（默认）：读从机数据
SpiRequest_t req = {
    .tx_data = {0x00, 0x00},     // dummy 字节用于产生时钟
    .len = 2,
    .role = SPI_ROLE_MASTER_RX,
    .rx_callback = my_rx_cb
};
SPI_SendAsync(&req, 0);  // 异步入队，0 表示不等待

// 从机发送：响应外部主机请求
SpiRequest_t req = {
    .tx_data = {0xDE, 0xAD},     // 要发送给主机的数据
    .len = 2,
    .role = SPI_ROLE_SLAVE_TX,
    .rx_callback = my_rx_cb
};
SPI_SendAsync(&req, portMAX_DELAY);
```

| 全局变量             | 类型                       | 说明                        |
|----------------------|----------------------------|-----------------------------|
| `hspi2`              | `SPI_HandleTypeDef`        | SPI2 句柄                   |
| `hdma_spi2_tx`       | `DMA_HandleTypeDef`        | DMA1 Stream4 (SPI2 TX)     |
| `hdma_spi2_rx`       | `DMA_HandleTypeDef`        | DMA1 Stream3 (SPI2 RX)     |
| `xSpiTxDmaSem`       | `SemaphoreHandle_t`        | TX 完成信号量（Binary）     |
| `xSpiRxDmaSem`       | `SemaphoreHandle_t`        | RX 完成信号量（Binary）     |
| `xSpiTxQueue`        | `QueueHandle_t`            | SPI 发送请求队列（长度 4）  |
| `spi_tx_buf[SPI_BUF_SIZE]`      | `static uint8_t[]`         | DMA 发送缓冲区（1024B）    |
| `spi_rx_buf[SPI_BUF_SIZE]`      | `static uint8_t[]`         | DMA 接收缓冲区（1024B）    |
| `s_current_role`     | `static SpiRole_t`         | 当前 SPI 角色缓存，避免冗余初始化 |

#### `usart1/usart_io_received.cpp` – 接收 + 分发

| 函数名                | 签名                                              | 说明                                                         |
|-----------------------|---------------------------------------------------|--------------------------------------------------------------|
| `io_ReadByte`         | `bool(uint8_t*)`                                   | 从 DMA 读取一个字节，并更新连接状态                          |
| `io_RxHandler`        | `void(void)`                                       | 主接收循环（每轮最多 32 字节）：读取字节，解析协议，分发数据包 |
| `io_DispatchPacket`   | `static void(Protocol_Packet_t*)`                  | 按命令字分发解析完成的数据包（含 `CMD_MOVE`→`uart_control_submit`、`CMD_SPI_TEST`→`spi_test_start`） |
| `io_ParseTimePayload` | `static bool(uint8_t*,uint8_t, uint32_t*)`         | 解析 `T:1234567890` 格式的有效负载                           |

---

### 4.7 存储（SD 卡 / SDIO + FatFs）

本项目的 SD 卡读写使用 FatFs 作为文件系统层，底层通过 SDIO 驱动提供扇区读写（`MMC_disk_*`），由 FatFs 的 `diskio.c` 胶合层完成对接。

关键文件：

- `lib/FATFS/source/diskio.c`：FatFs 低层磁盘 I/O 胶合层（对接 `MMC_disk_*`）
- `include/FATFS/storage.h`：声明 `MMC_disk_status/initialize/read/write/ioctl`
- `src/fuction/io/stroage/sdio_sd.c`：实现 `MMC_disk_*`（SDIO/SD 卡底层）
- `include/FATFS/detect_sd.h` / `src/fuction/io/stroage/detect_sd.c`：SD 卡就绪探测 + 全局阻断状态（防止反复失败重试）
- `include/FATFS/sd_storage.h`：上层 SD 文件读写封装 API
- `src/fuction/io/stroage/sd_read.cpp`：只读封装（`f_open`/`f_read`）
- `src/fuction/io/stroage/sd_write.cpp`：只写封装（`f_open`/`f_write`/`f_sync`）
- `src/fuction/io/stroage/sd_test.cpp`：挂载/卸载与读写校验自测
- `src/fuction/io/usb/fatfs_time.cpp`：提供 `get_fattime()`（`FF_FS_NORTC=0` 需要），由 RTC Unix 时间戳换算 FAT 日期（RTC 未初始化时返回固定 2025-01-01）

盘符与卷配置要点：

- `lib/FATFS/source/ffconf.h` 中 `FF_VOLUMES=1`：FatFs 仅会访问逻辑盘 0。
- **线程安全与文件锁（2026-10-11 起）**：`FF_FS_REENTRANT=1`（`FF_FS_TIMEOUT=1000`），`ffsystem.c` 中 `OS_TYPE=3`（FreeRTOS 互斥量，多任务可并发调用 FatFs）；`FF_FS_LOCK=4`（最多同时打开 4 个受控文件，`sd_lock.cpp` 备份/合并同时开 2 个文件在此限内）。
- `lib/FATFS/library.json`：新增声明 `srcDir=source`，让 PlatformIO 把 FatFs 源码纳入工程编译。
- `lib/FATFS/source/diskio.c` 中把“逻辑盘 0”映射为 SD 卡（`MMC_disk_*`），因此文件路径使用 `0:/...`。
- 挂载使用驱动字符串 `"0:"`（见 `sd_fatfs_mount()`），示例文件路径为 `"0:/sd_test.txt"`（见 `sd_test_rw()`）。

运行策略与鲁棒性（整合说明）：

- **单次操作即挂载/卸载**：`sd_read_file()` / `sd_write_file()` 内部会执行 `sd_fatfs_mount()`，并在本次读/写结束后立刻执行 `sd_fatfs_unmount()`（包含失败路径也会卸载）；`sd_test_rw()` 通过调用二者完成测试。
- **读写前先探测卡是否就绪**：`sd_fatfs_mount()` 内部会先调用 `sd_detect_ensure_ready()`（通过 `MMC_disk_initialize()` / `MMC_disk_status()` 探测）。探测失败会设置 `g_sd_card_blocked=1`，后续挂载/读写会快速失败，避免反复重试拖慢系统。
- **集中式错误判定与一次性日志**：读/写过程中遇到 FatFs `FRESULT` 错误会调用 `sd_detect_note_fresult(fr)`（逻辑集中在 `detect_sd.c`）。若判定为“介质异常/不可写/已移除”等需要阻断的错误（如 `FR_NOT_READY/FR_DISK_ERR/FR_WRITE_PROTECTED/FR_DENIED`），将触发阻断并仅在“首次进入阻断状态”时允许打印一条日志（通过 `sd_detect_take_log_pending()` 控制），避免刷屏。
- **抗死机不完整写入（覆盖写）**：对 `append=0` 的覆盖写采用“同目录临时文件→`f_sync`→旧文件备份→`f_rename` 替换”的两阶段更新策略（临时文件 `WRTMP.TMP`、备份文件 `WRBAK.BAK`，均为 8.3 文件名，适配未启用 LFN）。写入后额外执行 `disk_ioctl(0, CTRL_SYNC, ...)` 做底层同步。

SDIO 底层要点（2026-10-11 修正，`sdio_sd.c`）：

- **4 位数据线上拉**：PC8..PC11（D0..D3）改 `GPIO_PULLUP`，否则悬空会导致 CRC 错误甚至数据相位停滞（在 USB 中断上下文执行时表现为整机假死）；PC12（CK）由主机驱动，保持 `NOPULL`。
- **时钟**：`ClockDiv` 由 118（~400kHz）改为 2，即 `48/(2+2)=12MHz` 工作时钟；识别阶段 HAL 内部固定 400kHz，识别完成后该值生效。
- **4 位切换顺序**：`HAL_SD_ConfigWideBusOperation(SDIO_BUS_WIDE_4B)` 成对完成卡侧 ACMD6 与控制器侧配置；**之后严禁再调 `HAL_SD_InitCard()`**——其内部 CMD0 会把卡复位回 1 位，造成“控制器 4 位 / 卡 1 位”错配（命令能过，数据块读写全部失败）。
- **写后等待忙**：轮询写入返回仅代表数据段结束，卡内部仍在编程（DAT0 busy）；`SD_WriteBlocks` 需轮询 `HAL_SD_GetCardState()==HAL_SD_CARD_TRANSFER`（超时 1s 返回 `SD_TIMEOUT`），否则紧随的读命令会因卡无响应失败。
- **总线互斥**：`MMC_disk_read/write` 先 `sd_bus_take(250ms)` 再操作、结束 `sd_bus_give()`，与 USB MSC 的 `msc_read` 共用同一二值信号量（见 4.13）。

对外 API（`include/FATFS/sd_storage.h`）：

| 函数 | 签名 | 说明 |
|------|------|------|
| `sd_fatfs_mount` | `int(void)` | 挂载 SD 文件系统（逻辑盘 0，使用 `f_mount(..., "0:", 1)`） |
| `sd_fatfs_unmount` | `int(void)` | 卸载文件系统（`f_mount(NULL, "0:", 0)`） |
| `sd_read_file` | `int(const char*, uint8_t*, size_t, size_t*)` | 读文件到缓冲区，返回实际读取字节数 |
| `sd_write_file` | `int(const char*, const uint8_t*, size_t, int)` | 写文件；`append!=0` 追加，否则覆盖/新建 |
| `sd_test_rw` | `int(void)` | 写入固定内容→读回→memcmp 校验（串口打印结果） |

混编注意事项：

- FatFs 是 C 库：在 C++ 源文件中包含 `ff.h` 需要放在 `extern "C" { ... }` 中，避免符号名修饰导致链接问题。
- 上层封装（`sd_read/sd_write/sd_test`）当前使用 `Arduino.h` 的 `Serial` 做日志输出，适合在 `setup()` 或 FreeRTOS 任务中调用。

如何调用（不改主逻辑，按需在任意任务/调试命令中触发）：

- 读文件：`sd_read_file("0:/a.txt", buf, sizeof(buf), &n)`
- 写文件：`sd_write_file("0:/a.txt", data, len, 0)`（覆盖/新建）或 `sd_write_file("0:/a.txt", data, len, 1)`（追加）
- 自测：`sd_test_rw()`（写入固定文本→读回→校验，串口打印结果）

---

### 4.8 传感器数据拆解（`src/fuction/sensors/get_spi.cpp`）

SPI 接收回调（`spi_received.cpp`）将原始帧投递给本拆解任务，**仅做数据获取与拆解，不含任何计算**：

| 函数名            | 签名                                    | 说明                                                        |
|-------------------|-----------------------------------------|-------------------------------------------------------------|
| `get_spi_parse`   | `static void(const uint8_t*, uint16_t)` | 前缀验证（`0x53 0x52`）→ 单次 memcpy 拆 70B 载荷到全局 `g_spi_sensor` |
| `get_spi_task`    | `static void(void*)`                    | FreeRTOS 任务：阻塞接收拆解队列，逐帧调用 `get_spi_parse`   |
| `get_spi_log_task`| `static void(void*)`                    | 每秒抽样打印解析后的变量（`Serial.printf`，整数放大显示）   |
| `get_spi_submit`  | `void(const uint8_t*, uint16_t)`        | 由 SPI 回调触发，原始数据进拆解队列（非阻塞，满则丢帧）     |
| `get_spi_start`   | `void(void)`                            | 创建队列 + `get_spi`/`get_spi_log` 任务（动态分配）         |
| `get_spi_stop`    | `void(void)`                            | 删除任务与队列                                              |

**帧格式**（`spi.h`）：

```
| 0x53 (PREFIX0) | 0x52 (PREFIX1) | 载荷 70B |
```

**`SpiSensorData_t` 载荷布局（packed，70B）**：

| 偏移 | 字段 | 说明 |
|------|------|------|
| 0    | `marker_imu` (u8)   | IMU 时间戳标记 |
| 1    | `accel[3]` (float)    | 加速度计 x/y/z（÷100 = g） |
| 13   | `gyro[3]` (float)     | 陀螺仪 x/y/z（÷100 = °/s）|
| 25   | `orientation[4]` (float) | 四元数 x/y/z/w（÷1000） |
| 41   | `marker_gps` (u8)    | GPS 时间戳标记 |
| 42   | `latitude` (double)   | 纬度（÷1e7 = 度）|
| 50   | `longitude` (double)  | 经度（÷1e7 = 度）|
| 58   | `altitude` (double)   | 高度（÷100 = 米）|
| 66   | `gps_status` (i32)    | GPS 状态            |

> 全局：`extern SpiSensorData_t g_spi_sensor`（`spi.h`）。日志开关 `GET_SPI_LOG_ENABLE`。`imu_sensor.c` 为**空占位文件**。

---

### 4.9 UART 移动控制拆解（`src/fuction/control/uart_control.cpp`）

镜像 `get_spi.cpp` 范式：UART 分发（`CMD_MOVE`）→ 入队 → 独立 FreeRTOS 任务拆解 → 全局赋值：

| 函数名              | 签名                                     | 说明                                                     |
|---------------------|------------------------------------------|----------------------------------------------------------|
| `uart_control_parse`| `static void(const Protocol_Packet_t*)`  | 校验长度=16B，逐字段单浮点 memcpy 到 `g_uart_move` 的 4 个子项 |
| `uart_control_task` | `static void(void*)`                     | FreeRTOS 任务：阻塞接收队列，调用 `uart_control_parse`   |
| `uart_control_submit`| `void(const Protocol_Packet_t*)`        | 由 `io_DispatchPacket` case `CMD_MOVE` 触发，包入队（非阻塞，满则丢帧） |
| `uart_control_start`| `void(void)`                             | 创建队列 + `uart_ctrl` 任务（动态分配）                  |
| `uart_control_stop` | `void(void)`                             | 删除任务与队列                                           |

**移动指令载荷**（`UartMoveData_t`，16B，`io.h`）：

| 偏移 | 字段 | 说明 |
|------|------|------|
| 0    | `speed` (float)     | 速度    |
| 4    | `speed_x` (float)   | X 速度  |
| 8    | `speed_y` (float)   | Y 速度  |
| 12   | `steering` (float)  | 转向    |

> 全局：`extern UartMoveData_t g_uart_move`；`g_last_move_cmd_tick`（2026-11-15）每收到有效 CMD_MOVE 刷新一次，供 motorcontrol 超时停车。队列深度 2，满则丢帧；日志开关 `UART_CTRL_LOG_ENABLE`。

---

### 4.10 FPU 计算（`fp_calc.cpp` 胶水 + `include/calc/` 纯 C 模块，2026-10-18 拆分）

`fp_calc.cpp` 现为**薄胶水**：读全局 `g_spi_sensor` / `g_uart_move` → 调用 `include/calc/` 纯 C 模块 → 写 `g_fp_out`（`FpCalcOut_t`，packed）。整体受 `FP_CALC_ENABLE`（= `OPEN_CALC_FP`，**2026-11-15 起默认 1**）控制；`OPEN_CTRL_MAIN=1` 时由 motorcontrol 的 10ms 任务直接调 `fp_update()`，否则可用 FreeRTOS 包裹层 `fp_task_start()/fp_task_stop()`（静态栈 256w、10ms、prio1；已接管时返回 false 不重复开任务）。纯模块不依赖 HAL/Arduino/FreeRTOS，可在主机侧直接编译做单测。全部 float 运算（M4F FPU 仅单精度）：

| 模块（`include/calc/*.h` + `src/fuction/calculate/*.c`） | 职责 | 关键 API |
|---|---|---|
| `calc_guard.h` | 公共守卫（`static inline`）：有限性 / 限幅 / 斜率限制 / 符号 | `calc_is_finite*`、`calc_clampf`、`calc_slewf` |
| `attitude_calc` | 四元数归一化、欧拉角换算、Mahony 单步积分（带 `AttitudeMahonyState_t`） | `attitude_quat_to_euler`、`attitude_mahony_step` |
| `battery_calc` | 三路 INA226 库仑计：容量/功率/自适应采样间隔 | `battery_calc_init`、`battery_calc_next_interval_ms` |
| `motion_calc` | 霍尔计数→rpm→线速度、差速/转向混控、占空比↔线速度换算 | `motion_calc_update`、`motion_mix_differential/steer` |
| `pid_calc` | PID：微分先行、条件积分抗饱和、输出限幅、微分 LPF | `pid_calc_init/step/reset` |
| `geo_calc` | Haversine 球面距离（度输入，float 近似） | `geo_haversine` |
| `vehicle_model` | 车辆模型：指令→执行器、故障注入、轮速回算、齿条↔转角换算 | `vehicle_model_init/step/step_actuators/speed_from_counts`、`vehicle_model_inject_faults` |
| `csv_replay` | CSV 数据集回放（仅主机侧，固件 `build_src_filter` 排除）：分块 feed、时区解析、脏数据计数 | `csv_replay_init/feed/flush`、`csv_time_parse*`、`csv_replay_schema` |

**2026-10-18 修复**：原 Mahony 按 `(x,y,z,w)` 布局读 `orientation` 却套用 `(w,x,y,z)` 积分公式 → 修正轴错位；现固定四元数顺序 `(x,y,z,w)`，`q_dot = 0.5 * q ⊗ (gx,gy,gz,0)`，并改用单位四元数初始化（原 `fusion_quat` 全零会因模长检查永久卡死）。

`fp_calc.cpp` 对外接口（纯函数，无调度）：

| 函数名              | 签名            | 说明                                                        |
|---------------------|-----------------|-------------------------------------------------------------|
| `fp_quat_to_euler`  | `void(void)`    | ① 四元数 → 欧拉角 roll/pitch/yaw（弧度）+ yaw_rate          |
| `fp_pid_step`       | `void(void)`    | ② PID（增益常量占位，目标=0），输出 pid_roll/pitch/yaw      |
| `fp_haversine_float`| `void(void)`    | ③ GPS float 近似 Haversine（目标点常量占位）                |
| `fp_mahony_step`    | `void(void)`    | ④ Mahony 融合（dt/Kp/Ki 常量占位），输出 fusion_quat[4]     |
| `fp_motor_mix`      | `void(void)`    | ⑤ 差速混控：L=speed−pid_yaw，R=speed+pid_yaw，限幅 [-1,1] → `g_fp_out.motor_l/motor_r` |
| `fp_update`         | `void(void)`    | 主入口：顺序执行 ①→⑤ 并递增 frame_seq                       |

> 缺失输入（PID 增益/GPS 目标/Mahony dt）以 `#define` 常量占位，上游补充后替换。`FpCalcOut_t` 为 packed，取成员地址会触发非对齐访问（见 fp_pid_step 内注释）。

---

### 4.11 电机控制（`src/fuction/control/motor/`，2026-10-11 拆分为 motorA/motorB）

motorA（左电机）与 motorB（右电机）**独立控制**，共享硬件初始化定义在 `motorA.c`：

| 函数名                     | 签名                    | 所属   | 说明 |
|----------------------------|-------------------------|--------|------|
| `motor_hw_init`            | `bool(void)`            | 共享   | 幂等初始化：TIM4 CH3/CH4 PWM + PD12/13 方向 GPIO + ADC1（PC4=IN14，仅 `OPEN_SENSOR_ADC_MOTOR=1` 时配置，定义于 motorA.c） |
| `motor_hw_ready`           | `bool(void)`            | 共享   | 硬件就绪查询 |
| `motor_pwm_set`            | `void(uint32_t, float)` | 共享   | 按定时器通道设置占空比幅值（方向由各电机文件管） |
| `motor_adc_read`           | `void(float*, bool*)`   | 共享   | 读 PC4（ADC1_IN14），返回电压 V（12 位 / 4095 × 3.3V） |
| `motorA_init/set/stop`     | `void(float)` 等        | motorA | PD12 方向（1=正转/0=反转或停）+ TIM4_CH3 PWM |
| `motorB_init/set/stop`     | `void(float)` 等        | motorB | PD13 方向（1=正转/0=反转或停）+ TIM4_CH4 PWM |
| `motorA_start/stop_task`   | `void(void)`            | motorA | 创建/删除 `motA` 任务（动态分配，192w，优先级 1，10ms 周期） |
| `motorB_start/stop_task`   | `void(void)`            | motorB | 创建/删除 `motB` 任务（动态分配，192w，优先级 1，10ms 周期） |

硬件细节：
- **motorA**：方向 PD12（GPIO_OUT）+ PWM PD14 = TIM4_CH3（AF2）
- **motorB**：方向 PD13（GPIO_OUT）+ PWM PD15 = TIM4_CH4（AF2）
- **PWM**：84MHz/4/1000 ≈ 21kHz，`MOTOR_PWM_PERIOD=1000`，双通道独立调速换向
- **方向逻辑（变更）**：统一为 **1=正转 / 0=反转或停**（与旧版 12/13 互补对不同，接线需确认驱动板兼容）
- **ADC**：PC4 = ADC1_**IN14**（2026-11-08 修正：原误写 IN15，IN15 是 PC5），软件触发，采样 480 周期；仅 `OPEN_SENSOR_ADC_MOTOR=1` 时 motor_hw_init 才配置（与 power_adc 互斥，`#error` 保护）
- 全局状态：`g_motor_status_a` / `g_motor_status_b`（各自 duty/hw_ok）
- **FreeRTOS（命令队列）**：每电机独立任务 + 独立队列（4 项 × `MotorCmd_t`）；任务周期把 `g_fp_out.motor_l`（A）/ `motor_r`（B）经 `xQueueOverwrite` 入队（保最新帧）再 `xQueuePeek` 消费施加到硬件；堆分配 = 队列 + TCB + 栈，需确认 `configTOTAL_HEAP_SIZE` 余量
- **motorC 已撤销**（未预留口；motorC.c 仅存档）
- **正式链路（2026-11-15 启用，`OPEN_CTRL_MAIN=1`）**：`uart_control_parse` → `cmd_motion_control_submit` → motorcontrol 静态任务 `mctl`（10ms = `OPEN_CTRL_PERIOD_MS`）：先 `fp_update()` 再 ABS/稳定/差速 → `motorA/B` 直写；`mc_step` 入口双保护：`Uart_Connected_Flag==0`（链路断）或距最后一条有效 CMD_MOVE 超 `OPEN_CTRL_CMD_TIMEOUT_MS`（1000ms，实测按住 3-5Hz/帧间隔≤400ms 留 2.5 倍余量，不可降到 500ms 否则误判顿挫）→ `mc_apply(0,0,0)` 松手/断链即停车
- **副级开环链路已关**（`OPEN_CTRL_OPENLOOP=0`）：`motor_test_on_move` 单电机链路不再被调用
- **`motorA_start()/motorB_start()` 仍未被 `setup()` 调用**（任务+命令队列模式未启用）

### 4.12 INA226 功率监测（`src/fuction/sensors/power/INA226.c`）

移植说明：原文件依赖不存在的 `MyI2C`（F1 标准库软件 I2C），已重写为 **STM32F4 HAL 硬件 I2C1**（PB8=SCL / PB9=SDA，开漏+上拉，100kHz，器件地址 0x40）。保留原校准：R_SHUNT=0.1Ω、Current_LSB=0.05mA、CAL=0x03C5（实测修正值）。接口由原 `uint32_t` 改为 `bool + float`（原实现会丢负电流与小数）：

| 函数名                   | 签名                  | 说明                                        |
|--------------------------|-----------------------|---------------------------------------------|
| `INA226_Init`            | `bool(void)`          | 初始化 I2C1 + 读 Manufacturer ID（0x5449='TI'）验证在线 + 写配置/校准 |
| `INA226_GetBusVoltage`   | `bool(float*)`        | 总线电压 V（LSB 1.25mV）                    |
| `INA226_GetShuntVoltage` | `bool(float*)`        | 分流电压 V（LSB 2.5µV，有符号）             |
| `INA226_GetCurrent`      | `bool(float*)`        | 电流 A（LSB 0.05mA，有符号）                |
| `INA226_GetPower`        | `bool(float*)`        | 功率 W（LSB 1.25mW）                        |

> 所有读取返回 `false` = I2C 失败或未初始化，输出参数不写入。配置字 0x4527（4 次平均 / 1.1ms 转换 / 连续检测）。**当前未接入主循环**，需手动调用 `INA226_Init()`。注意：INA226 走 I2C 而非串口；调试输出需由上层 C++（SWO `Log`）打印——`.c` 文件不能 include `swo.h`（C++ class）。

### 4.13 USB MSC（Type-C 只读 U 盘，2026-10-11 新增）

通过 Type-C 把 SD 卡映射为 USB 大容量存储设备：**对 USB 主机恒为只读**（`IsWriteProtected` 恒 1，`msc_write` 恒返回 -1），固件（日志等）仍可写卡，两侧经 `sd_bus` 二值信号量共享 SDIO 总线。`usbd_msc*.c` 为 STM32Cube USB 设备类移植文件，复用 Arduino USBDevice 库的核心（`USBD_LL_*` / `USBD_Desc` / 端点 FIFO 表 `ep_def[]`）——该库仅在 `USBD_USE_CDC` 打开时参与构建；MSC bulk IN 复用表中已有的 0x82 端点（`-D MSC_EPIN_ADDR=0x82`），bulk OUT 沿用 0x01。

关键文件：

| 文件 | 说明 |
|------|------|
| `usb_msc_task.cpp` | `usb_msc_start_task()`（`setup()` 中调用，调度器启动前创建两个信号量）：静态任务 `usb_msc`（栈 512w，优先级 0）→ 让出 1 拍 → `sd_lock_boot()` 开机一次性查卡/脏卡恢复 → `usb_msc_hw_start()` → 每 200ms 调 `sd_lock_monitor()`；**2026-11-01 起同任务每 1000ms 组装 62B 定长 `sd_log_rec_t`**（accel/gyro/quat/GPS + 时间戳标记，`static_assert(sizeof==62)`）调 `sd_lock_write()` 落卡（采样周期受 2KB 会话缓冲约束） |
| `usb_msc.c` | 存储回调：`msc_read` = `sd_lock_usb_touch()` + `sd_lock_media_ok()` 检查 + `sd_bus_take(20ms)` + `SD_ReadBlocks()`；**总线忙不计介质故障**（让主机重试），**连续 3 次真实读错才** `sd_lock_media_error()` 锁存（单次偶发不再锁死整盘）；`msc_write` 恒 -1、`IsWriteProtected` 恒 1、`msc_getcap` 用 `SD_GetCardInfo`、Inquiry 标识 “a-little car MSC SD Card”；`usb_msc_hw_start()` = `USBD_Init`→`USBD_RegisterClass(USBD_MSC)`→`USBD_MSC_RegisterStorage`→`USBD_Start` |
| `sd_bus.c` | 二值信号量互斥 SDIO 总线；`sd_bus_take/give` 依 `__get_IPSR()` 自动选择任务/ISR 路径（ISR 内用 FromISR + `portYIELD_FROM_ISR`）。调用方：`MMC_disk_read/write`（250ms）与 `msc_read`（20ms，ISR 内非阻塞）。**注意**：`msc_read` 持锁后必须直调 `SD_ReadBlocks`，不可再调 `MMC_disk_read`（二值信号量不可重入，会自我死锁并误报介质错误） |
| `sd_lock.cpp` | 会话状态机 `NORMAL/LOCKED/FAULT`（**2026-10-18 简化**）：USB 读活动（`sd_lock_usb_touch()` 只递增计数）→ `sd_lock_usb_begin()` **只在 RAM 置 LOCKED，不再写 `LOCK.LCK`**（主机读盘期间不碰 SDIO 总线），固件写先进 2KB RAM 缓冲；空闲 >3s → `sd_lock_usb_end()`：先 `sd_fil_close()` 收尾常开句柄并把缓冲一次性落 `LOG.TMP`，**仅当本会话确实写过 `LOG.TMP`** 才挂载并追加合并进主日志（**2026-11-01 起主日志为 `LOG.BIN`**）+ 删临时文件，**不做 `LOG.BAK` 整文件备份**（会与主机读盘抢总线）回 NORMAL；`sd_lock_media_error()`（ISR 安全，只置标志）→ FAULT + `sd_detect_block_ops()` + 报警；`sd_lock_boot()` 开机只查一次卡，残留 `LOCK.LCK` 只作**旧固件**脏卡清理（删锁文件与可疑 `LOG.TMP`）。写入入口 `sd_lock_write()`（**2026-11-01 句柄化，已有调用者**）：`sd_host_busy()`（LOCKED 或活动计数未被 monitor 消费）→ 只进 2KB RAM 缓冲 `s_lbuf`（满则丢本条，**不锁存介质故障**），会话结束统一落 `LOG.TMP`；主机空闲 → 常开句柄 `s_fil` 直写 `LOG.BIN`（不足一个扇区 0 次卡事务），满 32 行或 1s 才 `f_sync`（sync 才写 FAT/目录/FSInfo）；`f_write` 失败 → `sd_fil_discard()` 只丢句柄 + `sd_lock_media_error()` 置 FAULT |
| `fatfs_time.cpp` | `get_fattime()`：RTC Unix 时间戳 → FAT 日期（公历换算），RTC 未初始化返回 2025-01-01 |
| `usbd_msc.c` / `usbd_msc_bot.c` / `usbd_msc_scsi.c` / `usbd_msc_data.c` | STM32Cube MSC 类移植：类实例与 HS/FS/Other-Speed 配置描述符；BOT 状态机（`IDLE/DATA_OUT/DATA_IN/LAST_DATA_IN/SEND_DATA/NO_DATA`，CBW 签名 `0x43425355` / CSW `0x53425355`，`GET_MAX_LUN=0xFE`、`BOT_RESET=0xFF`）；SCSI 命令（TestUnitReady/Inquiry/ReadCapacity10/16/ReadFormatCapacity/ModeSense6/10/RequestSense/StartStopUnit/Read10/Read12/Write10/Write12/Verify10…）；标准数据表。`SCSI_Write10/12` 入口即因 `IsWriteProtected=1` 返回 `WRITE_PROTECTED` sense |

数据通路与互斥链：

```
USB 主机 CBW(READ10) → USBD_MSC_DataOut → MSC_BOT_DataOut → SCSI_ProcessCmd
  → SCSI_Read10 → SCSI_ProcessRead → msc_read()
      ├─ sd_lock_usb_touch()        （ISR 只递增活动计数）
      ├─ sd_bus_take(20ms)          （总线被固件占用 → 返回 -1，主机自行重试）
      ├─ SD_ReadBlocks() → SDIO DMA
      └─ sd_bus_give()              （连续 3 次真实读错 → sd_lock_media_error() 置 FAULT + 报警）
固件 FatFs 写 → MMC_disk_read/write → sd_bus_take(250ms) → SDIO → sd_bus_give()
```

已知限制：

- `sd_lock_write()` **2026-11-01 已接入**（usb_msc 任务每 1s 落 62B 定长记录）；采样周期受 2KB 会话缓冲约束——提高频率前需先完成 MSC 异步 worker，否则缓冲几十秒写满。
- 开机无卡则 USB-MSC 不启动（直到复位）；写卡中途掉卡置 FAULT 后同样需复位恢复。
- `usbd_msc*` 为上游移植文件，改动需与 STM32Cube USB 类保持对照。

---

### 4.14 控制算法与指令下发层（`include/calc/` + `src/fuction/control/motion/`，2026-11-01/02 新增）

纯 C、主机可测（已纳入 `[env:native]`），**不触碰 HAL/FreeRTOS、不自起任务**（入口由调用方驱动）。**2026-11-15 已接入主流程**（`OPEN_CTRL_MAIN=1`：`uart_control_parse` 提交 → motorcontrol `mctl` 10ms 任务调用）：

| 模块 | 职责 | 关键 API |
|---|---|---|
| `abs_brake` | ABS 点刹 + 反向切换：目标方向与当前转动方向相反或目标为 0（驻车）时反向点刹，频率/力度随 \|v\| 升高、力度按 `duty_decay_per_s` 衰减；\|v\|<`v_stop_mps` 结束换向/保持；目标翻回并持续 `confirm_s` 直通；超时 `ABS_TIMEOUT` 撤力输出 0 | `abs_brake_init/reset/update`；状态 `ABS_IDLE/BRAKING/HOLD/TIMEOUT` |
| `wheel_speed_calc` | 霍尔轮速估计：计数增量→电机 rpm→输出轴 rpm→线速度，一维卡尔曼（匀速模型）平滑低速离散噪声，计数由调用方注入 | `wheel_speed_init/reset/update` |
| `speed_pi_calc` | 轮速环增量式 PI：内核 CMSIS-DSP `arm_pid_f32`（ARM 侧内联免链接 .a，`SPEED_PI_HAVE_CMSIS` 探测；主机侧同内存布局自实现 + `_Static_assert` 校验）；安全层 = 输出限幅 + 抗饱和 + 静摩擦补偿 + 转向死区；只降 PWM，主动制动交 ABS | `speed_pi_init/reset/step`、`speed_pi_apply_deadband` |
| `stability_calc` | 车身稳定 `steer_trim=clamp(k_yaw*yaw_rate+k_roll*roll, ±trim_limit)` + 输出低通；IMU 失效/超龄立即归零且不走低通；堵转守卫 `stall_guard_step`（\|I\| 大且 \|v\| 小持续 `hold_s` → `STAB_FAULT_STALL`） | `stability_calc_init/reset/update`、`stall_guard_init/reset/step` |
| `cmd_motion_control` | 指令下发层：`CMD_MOVE` 4 字段 → 逐字段有限性守卫（非法按 0，不整帧丢）→ ABS 点刹 → 稳定 trim 叠加 → 差速混控（`CMD_MIX_STEER_GAIN=0.5` 待标定）→ 左右占空 -1..1；闭环变体 `_update_fb` 注入轮速走 PI | `cmd_motion_control_init/submit/update/update_fb/reset`；`CmdMotionOut_t{duty_l,duty_r,abs_state,abs_ok,steer_trim,faults,speed_loop_active}` |

车辆参数默认值（`cmd_motion_cfg_defaults`，待实测替换）：减速比 18.8、CPR 44、轮周长 0.204 m、空载输出 530 rpm。

单测：`test/test_calc_abs`（11 用例 / 38 断言）、`test/test_calc_control`（13 用例 / 42 断言）。

---

### 4.15 传感器接入（`include/sensors/` + `src/fuction/sensors/` + `sensor_loop`，2026-11-08 新增）

| 模块 | 职责 | 关键 API / 参数 |
|---|---|---|
| `hall_speed_calc`（纯 C，`calculate/hall/`） | 霍尔方波测速：边沿时间戳→周期→频率→rpm→带符号线速度；超时（默认 500ms）归零重新起算、无符号回绕安全、`max_speed_mps` 限幅 | `hall_speed_init/reset/on_edge/tick`；`HallSpeedState_t{period_us,freq_hz,rpm,speed_mps,dir,ready,valid}` |
| `hall_sensor`（PD10/PD11 = 同一编码器 A/B） | GPIO 上拉 + 双边沿中断，中断内只记时间戳/方向（正交四倍频），轮询消费；标定 JGB37-520：CPR 44×18.8 = 827.2 边沿/轮圈，轮周长 0.204m，限幅 1.5m/s；1s 日志 `HALL_SENSOR_LOG_EN` | `hall_sensor_init/poll/state`；`HALL_SENSOR_DIR_INVERT` 反向 |
| `power_adc`（PC4/ADC1_IN14） | 驱动电流检测（100 mV/A 单向，I=V(mV)/100）：64 次连续块采样平均（≈1.5ms 覆盖 31 个 PWM 周期）+ 寄存器级 CR2 自校准（框架无 HAL_ADCEx）+ VREFINT 反推 VDDA 算 mV/LSB + 1s 窗口 min/max/avg 统计；**实测单路电流读数不稳，`OPEN_SENSOR_ADC_POWER=0` 默认关闭** | `power_adc_init/poll/read/last_raw`；`POWER_ADC_LOG_EN`；`PWR_ADC_SCAN_PROBE` 临时全通道探针 |
| `sensor_loop` | 临时验证任务（`xTaskCreateStatic`，2ms 轮询，因 `vTaskStartScheduler()` 后 Arduino `loop()` 不执行）；**`setup()` 中已被注释停用** | `sensor_loop_start()` |

开关互斥（`open_calc.h` 编译期 `#error`）：`OPEN_SENSOR_ADC_POWER` 与 `OPEN_SENSOR_ADC_MOTOR` 争用 PC4 只能开一个；`OPEN_SENSOR_HALL=1`、`OPEN_SENSOR_ADC_POWER=0` 为当前默认。

---

## 5. 流程图

### 5.1 任务执行流程

```
vIoRxTask()  (每 5ms)
  └── io_RxHandler()
    ├── io_ReadByte()（最多 32 次迭代）
    │     ├── IO_HasNewData() 检查
    │     ├── IO_GetRxData() → 成功更新 g_last_rx_tick & Uart_Connected_Flag
    │     └── 失败则 io_UpdateUartLinkState()
    ├── Protocol_ParseByte() 处理每个字节
    │     └── STATE_IDLE → STATE_HEADER1 → STATE_HEADER2 → STATE_LEN → STATE_CMD → STATE_DATA → STATE_CHECKSUM
    └── io_DispatchPacket() 收到完整帧后分发
      ├── CMD_HEARTBEAT → 发送 ACK {0x00,0x00}
      ├── CMD_LED_CTRL  → triggerSlowBlink()（呼吸包触发 LED1 慢闪）
      ├── CMD_RESET     → NVIC_SystemReset()
      ├── CMD_TIME_REQ  → triggerDiagPulse(2) + TimeSync_OnTimeRequest()
      ├── CMD_TIME_DATA → triggerDiagPulse(2) + TimeSync_OnTimeData()
      ├── CMD_MOVE      → uart_control_submit()（16B 载荷 → 全局 g_uart_move）
      └── CMD_SPI_TEST  → spi_test_start()（启动 SPI 回环自测）

（在 io_RxHandler 中每收到完整帧还会先调用 probe_uart_rx_packet() 打印）

vHeartbeatTask() (每 100ms)
  └── send_io_data() → io_SendPacket(CMD_HEARTBEAT, {0x01,0x02}, 2)
  （内部 1s 节流）

vLedTask() (每 10ms)
  └── led_blink() → led_blink1()
    ├── keyScan()          → 按键按下时 param = 1
    ├── updateDiagPulse()  → LED1 诊断脉冲
    ├── checkAndStartFastBlink() → 若 param “数值改变且非 0” → 进入快闪
    ├── updateFastBlink()  → 100ms 翻转，持续 3 秒；结束后恢复快闪前模式并清零 param
    ├── updateSlowBlink()  → 1s 翻转（慢闪模式）
    └── normalBlink()      → 已禁用

连接状态联动（在 IO 线程内更新）：
- 收到新数据且此前断开：`io_ReadByte()` 置连接标志并调用 `triggerSlowBlink()`
- 超时断连：`io_UpdateUartLinkState()` 调用 `led_setDisconnected()` 并触发诊断脉冲
```

### 5.2 数据流：时间同步

```
主机：  CMD_TIME_REQ ──────────────────────────────────────────► 设备
设备：  TimeSync_OnTimeRequest() → io_SendPacket(CMD_TIME_DATA, "T:时间戳") ► 主机

主机：  CMD_TIME_DATA("T:1234567890") ──────────────────────────► 设备
设备：  TimeSync_OnTimeData() → TimeSync_SetLocalTimestamp() → TimeSync_SaveToStorage()
```

### 5.3 LED 行为状态机

```
启动默认：MODE_SLOW（慢闪）；断连：MODE_NORMAL（熄灭）

        ┌──────────────────────┐
        │     MODE_NORMAL      │
        │ 断连/熄灭（不闪烁）  │
        └───────┬──────────────┘
          │ 重连收到数据 或
          │ 收到 CMD_LED_CTRL
          ▼
        ┌──────────────────────┐
        │      MODE_SLOW       │
        │ 每 1s 翻转一次 LED   │
        └───────┬──────────────┘
          │ param “数值改变且非 0”
          │（例如按键按下）
          ▼
        ┌──────────────────────┐
        │      MODE_FAST       │
        │ 每 100ms 翻转 LED    │
        │ 持续 3 秒后恢复到    │
        │ 触发前模式，并清零   │
        │ param                │
        └──────────────────────┘

叠加：任何时刻均可调用 triggerDiagPulse() 发出诊断脉冲
  （最多 9 个等待脉冲；ON=60ms, OFF=90ms）
```

### 5.4 数据流：SPI 传感器接收（60Hz）

```
spi_received_task（每 16ms）
  → 构造 128B 帧 "ST<n> " + 空格填充
  → SPI_SendAsync(&req) 入队（MASTER_RX）
    → vSpiSendTask 出队 → spi_do_transfer() → DMA 全双工
    → 完成回调 spi_received_callback(OK, _rx_copy, len)
      → spi_received_process() → get_spi_submit() 进拆解队列
        → get_spi_task 出队 → get_spi_parse() 前缀验证 → memcpy 到 g_spi_sensor
spi_log_task（每 500ms）→ 达到 60 帧抽样打印
get_spi_log_task（每秒）→ 打印 acc/gyr/quat/lat/lon/alt/st/imu/gps
```

### 5.5 数据流：UART 移动控制

```
主机： CMD_MOVE + 16B 载荷 ────────────────────────────────────► 设备
  io_RxHandler → Protocol_ParseByte → io_DispatchPacket case CMD_MOVE
    → uart_control_submit(pkt) 入队
      → uart_ctrl 任务出队 → uart_control_parse() 长度校验
        → 逐字段 memcpy 到 g_uart_move.{speed,speed_x,speed_y,steering}
```

> 2026-11-02 新增下发层 `cmd_motion_control`（ABS/稳定/PI → 左右占空，见 4.14）；**2026-11-15 已接入**（`OPEN_CTRL_MAIN=1`）：`uart_control_parse` 校验后 `cmd_motion_control_submit`，由 motorcontrol `mctl` 10ms 任务推进（先 `fp_update` 再下发占空），并带 CMD_MOVE 1000ms 超时/链路断双保护；`motor_test_on_move` 开环链路已关（`OPEN_CTRL_OPENLOOP=0`）。

### 5.6 数据流：USB MSC 读盘（只读）

```
USB 主机： CBW(READ10) ──────────────────────────────► 设备
  USBD_MSC_DataOut → MSC_BOT_DataOut → SCSI_ProcessCmd → SCSI_Read10/12
    → SCSI_ProcessRead → msc_read()
      ├── sd_lock_usb_touch()       （ISR 上下文只递增活动计数）
      ├── sd_lock_media_ok() 检查
      ├── sd_bus_take(20ms)         （被固件占用 → -1，主机重试）
      ├── SD_ReadBlocks() → SDIO DMA
      └── sd_bus_give()             （连续 3 次真实读错 → sd_lock_media_error() → FAULT + 报警）

sd_lock_monitor()（usb_msc 任务，每 200ms）
  ├── 活动计数变化 → sd_lock_usb_begin()：仅 RAM 置 LOCKED（不写卡）
  ├── 主机空闲且句柄常开 → 满 32 行或 1s → f_sync 落 LOG.BIN
  ├── FAULT → sd_fil_discard()：只丢句柄，不再对卡做任何 I/O
  └── 空闲 >3s → sd_lock_usb_end()：sd_fil_close + RAM 缓冲一次性落 LOG.TMP
        → 仅当写过 LOG.TMP 才合并进 LOG.BIN（无 LOG.BAK 备份）→ NORMAL

固件落卡 sd_lock_write()（usb_msc 任务每 1s 塞 62B 定长 sd_log_rec_t）
  ├── 主机在/刚读盘 sd_host_busy() → 只进 2KB RAM 缓冲 s_lbuf（满则丢本条，不置 FAULT）
  └── 主机空闲 → 常开句柄 s_fil f_write LOG.BIN（不足一扇区 0 次卡事务）
        → 满 32 行或 1s 才 f_sync；写失败 → sd_fil_discard() + sd_lock_media_error() → FAULT

FatFs 落盘路径： MMC_disk_write → sd_bus_take(250ms) → SDIO → sd_bus_give()
```

---

## 6. 模块间依赖关系

| 源文件                   | 直接使用                 |
|--------------------------|--------------------------|
| `main.cpp`               | `swo.h`（`Log.begin(1000000)`）, `led_pwm.h`, `io.h`, `key.h`, `timesync.h`, `system.h`, `spi.h`, `probe_uart.h`, `usb_msc.h`（`usb_msc_start_task`）, `open_calc.h`, `calc/fp_calc.h`（`fp_task_start`）, `sensor_loop.h`（已注释）, `motorcontrol.h`（OPEN_CTRL_MAIN）, FreeRTOS API |
| `freertos_tick_hook.c`   | `FreeRTOS.h`/`task.h`, HAL（`osSystickHandler` + 静态 idle/timer 任务内存） |
| `swo/swo.cpp`            | `swo.h`, FreeRTOS 信号量, TPIU/ITM 寄存器（框架未提供 TPIU 定义，自行声明 0xE0040000） |
| `rtc_init.cpp`           | Arduino HAL（RTC, PWR, RCC）          |
| `timesync.cpp`           | `io.h`, `timesync.h`     |
| `timeshow.cpp`           | `timesync.h`, FreeRTOS 任务 API |
| `detect_tim.cpp`         | `system.h`, Arduino HAL  |
| `light-blink.cpp`        | `led_pwm.h`, `key.h`, FreeRTOS, Arduino API |
| `light-pwm.c`            | `led_pwm.h`, HAL（TIM, GPIO, DMA） |
| `key.c`                  | `key.h`, `led_pwm.h` （访问 `param`） |
| `protocol.c`             | `io.h`, `led_pwm.h` （访问 `triggerDiagPulse`） |
| `usart1/usart1_io.c`            | `io.h`, `led_pwm.h` （访问 `triggerDiagPulse`） |
| `usart1/usart1_io_send.cpp`     | `io.h`, `led_pwm.h`, `probe_uart.h` （访问 `triggerDiagPulse`） |
| `usart1/usart_io_received.cpp`  | `io.h`, `timesync.h`, `led_pwm.h`, `spi.h`, `probe_uart.h` （触发 `uart_control_submit`/`spi_test_start`） |
| `usart1/probe_uart.cpp`         | `probe_uart.h`, `io.h`, Arduino Serial |
| `spi.c`                  | `spi.h`（SPI2 主机模式 + DMA1 Stream3/4 收发）|
| `spi_received.cpp`       | `spi.h`（60Hz 轮询接收 + 拆解触发） |
| `spi_send.cpp`           | `spi.h`（`SPI_SendData` 便捷 API） |
| `get_spi.cpp`            | `spi.h`, FreeRTOS（传感器拆解→`g_spi_sensor`） |
| `uart_control.cpp`       | `io.h`, FreeRTOS（`CMD_MOVE`→`g_uart_move` + 刷新 `g_last_move_cmd_tick`）, `motion/cmd_motion_control.h`（OPEN_CTRL_MAIN）, `motor_test.h`（OPENLOOP） |
| `fp_calc.cpp`            | `calc/fp_calc.h`, `calc/attitude_calc.h`, `calc/pid_calc.h`, `calc/motion_calc.h`, `calc/geo_calc.h`, `spi.h`（g_spi_sensor）, `io.h`（g_uart_move）, `swo.h`（纯计算胶水，无调度） |
| `calculate/*.c`          | `calc/*.h` + `math.h`（纯 C，无 HAL/Arduino/FreeRTOS，native 单测直接编译；`speed_pi_calc.c` ARM 侧另含 framework-cmsis-dsp `arm_pid_f32` 内联） |
| `control/motion/cmd_motion_control.c` | `calc/calc_guard.h`, `calc/motion_calc.h`, `calc/speed_pi_calc.h`, `calc/stability_calc.h`, `calc/abs_brake.h`（纯 C，2026-11-15 经 motorcontrol 接入主流程） |
| `control/motor/motorcontrol.c` | `open_calc.h`, `motion/cmd_motion_control.h`, `calc/fp_calc.h`, `motorA.h`/`motorB.h`, `io.h`（`Uart_Connected_Flag`/`g_last_move_cmd_tick`）, FreeRTOS 静态任务（OPEN_CTRL_MAIN 才编译） |
| `loop/sensor_loop.cpp` | `sensor_loop.h`, `sensors/hall_sensor.h`, `sensors/power_adc.h`, FreeRTOS 静态任务（当前未启动） |
| `sensors/hall/hall_sensor.cpp` | `sensors/hall_sensor.h`, `open_calc.h`, HAL/GPIO 中断, `swo.h`（C++） |
| `sensors/power/power_adc.cpp` | `sensors/power_adc.h`, `open_calc.h`, HAL ADC, `swo.h`（C++） |
| `motor_test.cpp`         | `motor_test.h`, `motorA.h`, `io.h`（`UartMoveData_t`）, `swo.h`, Arduino |
| `motorA.c`               | `motorA.h`, `motor_common.h`, `motorB.h`（B 引脚宏）, `calc/fp_calc.h`（g_fp_out.motor_l）, FreeRTOS, HAL（TIM4/ADC1/GPIO） |
| `motorB.c`               | `motorB.h`, `motor_common.h`, `motorA.h`（共享硬件）, `calc/fp_calc.h`（g_fp_out.motor_r）, FreeRTOS, HAL（GPIO） |
| `INA226.c`               | `INA226.h`, HAL（I2C1/GPIO）——C 文件，不可含 swo.h |
| `spi_test.cpp`           | `spi.h`, FreeRTOS, Arduino（SPI 回环自测） |
| `sdio_sd.c`              | `sdio_sd.h`, `storage.h`（实现 `MMC_disk_*` 供 FatFs diskio 调用）, `sd_bus.h`（总线互斥） |
| `sd_read.cpp`            | `sd_storage.h`, FatFs `ff.h`（只读 `f_open/f_read`） |
| `sd_write.cpp`           | `sd_storage.h`, FatFs `ff.h`（只写 `f_open/f_write/f_sync`） |
| `sd_test.cpp`            | `sd_storage.h`, FatFs `ff.h`（挂载/卸载 + 读写自测） |
| `usb/usb_msc.c`          | `usb_msc.h`, `storage.h`/`sdio_sd.h`（`SD_ReadBlocks`/`SD_GetCardInfo`）, `sd_bus.h`, `sd_lock.h`, USBDevice `usbd_core.h`/`usbd_msc.h`/`usbd_desc.h`（纯 C） |
| `usb/usb_msc_task.cpp`   | `usb_msc.h`, `sd_lock.h`, `sd_bus.h`, `spi.h`（`g_spi_sensor` 落卡记录）, `swo.h`, FreeRTOS 静态任务（C++） |
| `usb/sd_lock.cpp`        | `sd_lock.h`, `sd_storage.h`, `detect_sd.h`, FatFs `ff.h`, `swo.h`, FreeRTOS（C++，含 `extern "C"` 包 FatFs） |
| `usb/sd_bus.c`           | `sd_bus.h`, FreeRTOS 信号量, HAL（`__get_IPSR`） |
| `usb/fatfs_time.cpp`     | `timesync.h`（RTC Unix 时间戳）, FatFs `ff.h`（`get_fattime`） |
| `usb/usbd_msc*.c`        | STM32Cube USB 设备类（`usbd_core`/`usbd_desc` 来自 Arduino USBDevice 库） |

---

## 7. 构建配置

- **平台**：`ststm32`
- **开发板**：`genericSTM32F407VET6`
- **框架**：`arduino`
- **烧录方式**：`stlink`
- **串口监视器**：115200 波特率（`/dev/ttyACM*`）
- **编译标志**：
  - USB：`-D USBCON`、`-D USBD_USE_CDC`、`-D USBD_IRQ_PRIO=5`（覆写框架 `usbd_conf.h` 默认 1，降低 USB 中断优先级）、`-D CUSTOM_USBD_PID=0x5720`（覆写框架默认 PID，`USBDevice/src/usbd_desc.c`）、`-D MSC_EPIN_ADDR=0x82`（MSC bulk IN 改用 FIFO 表中已有的 0x82，头文件默认 0x81）
  - SD：`-D SDMMC_DATATIMEOUT=0x00FFFFFFU`
  - 包含路径：`include/`、`include/usb/`、`include/FATFS/`、`include/FreeRTOS/`、`lib/FreeRTOS/include/`、`lib/FreeRTOS/portable/GCC/ARM_CM4F/`、`lib/FATFS/source/`
  - FPU：`-mfloat-abi=hard -mfpu=fpv4-sp-d16`
- **默认环境**：`[platformio] default_envs = genericSTM32F407VET6`（避免 `pio run` 误编译 native）
- **本地库备份（2026-11-02）**：`lib/bak/` 存整仓 CMSIS/CMSIS-DSP（gitignore 不入库）；固件与 native 均 `lib_ignore = CMSIS, CMSIS-DSP, bak`，只用 framework-cmsis-dsp 头文件（`arm_pid_f32` 为 inline，无需链接 .a）
- **主机侧单元测试环境 `[env:native]`（2026-10-18 新增，2026-11-15 更新）**：`platform=native`、`test_framework=unity`、`test_build_src=yes`、`build_flags=-Iinclude -Isrc/fuction/control/motion -DCALC_HOST_TEST=1 -DPIO_PROJECT_DIR=... -DOPEN_CALC_ABS=1 -DOPEN_CALC_STABILITY=1`，`build_src_filter` 纳入 `fuction/calculate/` 下 12 个纯 C 模块（battery/motion/pid/attitude/geo/vehicle_model/abs_brake/stability_calc/wheel_speed_calc/hall/hall_speed_calc/speed_pi_calc/csv_replay）+ `fuction/control/motion/cmd_motion_control.c`（`fp_calc.cpp` 薄胶水不纳入），`lib_ignore=CMSIS, CMSIS-DSP, bak`，不碰 HAL/Arduino/FreeRTOS
  - 运行：`/home/admin1/.platformio/penv/bin/pio test -e native`（单模块：`-f test_calc_battery` 等）
  - 用例映射见 `test/README`（**abs/control/hall 三套待补**）；2026-11-15 实测 `pio test -e native`：11 个用例集，123 用例全部通过：
    - `test_calc_attitude`：Mahony/四元数（零/NaN 四元数、零加速度、dt=0、模长保持、修正方向）｜14 用例｜42 断言
    - `test_calc_battery`：电量计（NaN/Inf/突降拒绝、零保持、电压塌陷/离群、dt 钳位、容量钳位、自适应间隔、剩余时间）｜20 用例｜65 断言
    - `test_calc_motion`：运动学（计数→rpm/线速度、dt=0/跳变拒绝、差速/转向混控饱和、NaN/NULL）｜11 用例｜57 断言
    - `test_calc_pid`：PID（比例/积分/微分先行、输出限幅、条件抗饱和、积分限幅、dt<=0/NaN 拒绝、复位、限幅交换）｜10 用例｜33 断言
    - `test_calc_geo`：GPS Haversine（同点、正北/正东、对跖点、NaN/纬度越界/NULL 输出）｜7 用例｜21 断言
    - `test_calc_vehicle`：车辆模型（直线计数、圆环闭合、阿克曼内外轮、差速降级、指令超时/链路/编码器/IMU 故障、轮速回算、速度 PID 闭环、电池自适应 dt、齿条齿轮回程）｜19 用例｜73 断言
    - `test_calc_dataset`：python-pan CSV 数据集回放（真实录制 `records/pan_*.csv` 7 字节分块增量喂入、行内显式时区偏移、文件名本地戳 UTC+8 对齐、脏行/缺列/截断/未知表头拒绝、随机脏行分类计数）｜7 用例｜72 断言
    - `test_calc_edge`：跨模块压力（battery/pid/attitude/motion/mix 伪随机 NaN/Inf/极大值/零值注入）｜6 用例｜32 断言
    - `test_calc_abs`：ABS 点刹（反向触发、频率/占空随 \|v\| 映射、力度衰减、低速换向、超时撤力、确认直通、驻车保持）｜11 用例｜38 断言
    - `test_calc_control`：控制链（卡尔曼轮速平滑/非法 dt、PI 比例与限幅、转向死区、稳定 trim 与 IMU 门控、堵转守卫、指令层 PI 接管/ABS 旁路/堵转故障）｜13 用例｜42 断言
    - `test_calc_hall`：霍尔测速（首边沿只起算、204ms 周期→4.902Hz→294.1rpm→1.0m/s、反向带负号、限幅 0.5m/s、超时归零后重新起算）｜5 用例｜22 断言（2026-11-15 实测通过）

---

## 8. 要点与备注

1. **任务驱动**：应用逻辑由 FreeRTOS 任务驱动。
2. **DMA 循环缓冲区**：USART1 RX 使用 DMA 循环模式，通过软件指针跟踪来替代中断驱动的 UART 接收，减少中断负载。
3. **（P0 修复）USART1 TX 真异步 DMA**：发送路径改为“上层只入队立即返回 + 底层 DMA 分段发送 + TX 完成回调续传”，避免 `vHeartbeatTask()` 等任务因等待发送完成而阻塞。
   - **历史根因（阻塞/卡死）**：在 Arduino-STM32 框架下，`HAL_UART_Transmit_DMA()` 完成后会依赖 UART 的 TC 中断收尾并恢复 `gState`；若 USART1 中断链路/回调链路不完整，可能导致 UART 长期 `BUSY`，上层轮询/等待超时，进而拖慢或阻塞任务。
   - **当前实现要点**：
     - TX DMA 配置 `MemInc = ENABLE`，支持一次 DMA 发送连续多字节帧。
     - 必须启用 `USART1_IRQn`（DMA 发送完成后的 TC 收尾需要）。
     - 采用 `serial_t` wrapper（见 `uart.h`）对接 Arduino core 的 ISR/Callback，避免自定义同名 `USART1_IRQHandler`/`HAL_UART_*Callback` 带来的多重定义或非法解引用风险。
4. **心跳协议**：即使 `Uart_Connected_Flag = 0`，也允许发送心跳包以建立连接。
5. **诊断 LED**：LED1（PA7）通过可配置的脉冲模式提供视觉诊断。
6. **PWM 呼吸灯**：LED0（PA6）使用 TIM3 PWM，配合 TIM6 更新事件驱动的 DMA 传输呼吸灯表。
7. **时间同步**：通过串口交换 Unix 时间戳，有效负载格式为 `T:` 前缀。
8. **掉电记忆**：时间戳保存至 EEPROM，包含魔数 + CRC32 + 合理性范围校验。
9. **临界区保护**：在 `timesync.cpp` 中使用 FreeRTOS `taskENTER_CRITICAL()` 保护时间基准更新。
10. **已禁用代码**：`normalBlink()` 被 `while(0)` 禁用；部分测试引脚代码被注释掉。
11. **SPI2 双模驱动 + 链路状态机**：SPI2 支持双模式（主机接收/从机发送），运行时通过 `SPI_SetRole()` 切换，切换时 `HAL_SPI_MspDeInit` 完整释放 GPIO/DMA/时钟。内置链路健康监测：连续失败计数 → `DEGRADED` → `DOWN`（≥3 次），从机失败自动重试（5s 超时），主机单次超时即返回。外部通过 `SPI_RequestRecovery()` 完整重建外设。信号量 `xSpiTxDmaSem`/`xSpiRxDmaSem` 用于 ISR 与任务间同步。初始化流程：`MX_DMA_Init()` → `MX_SPI2_Init()`（在 `setup()` 中调用）。
12. **错误处理与自动恢复**：`io_ErrorHandler()` 置 `System_Error_Flag` 并在 5 秒后执行系统复位。UART1 另外具有轮询检测（ORE/FE/NE/PE 错误标志）、TX DMA 卡死看门狗（2s 超时）与 `io_Uart1Recover()` 自动恢复机制，避免错误累计导致通信僵死。
13. **SPI 传感器接收链路（60Hz）**：`spi_received.cpp` 以 ~62.5Hz 轮询构造 128B 测试帧下发给 SPI 从机，完成后回调 `get_spi.cpp` 拆解 70B 载荷（前缀 `0x53 0x52` 验证）到全局 `g_spi_sensor`。日志开关注释 `GET_SPI_LOG_ENABLE`；`imu_sensor.c` 为占位文件。`SPI_BUF_SIZE` 已扩至 1024，CS（PB12）改为**软件 GPIO** 控制并加 ~1µs 建立时间。
14. **UART 移动控制拆解**：`uart_control.cpp` 镜像 `get_spi` 范式，`CMD_MOVE (0x22)` 的 16B 载荷（speed/speed_x/speed_y/steering 各 float）在独立任务中逐字段拆到全局 `g_uart_move`，队列深 2 满则丢帧。拆解/日志任务栈需 ≥512w（`Serial.printf` 含多个 `%ld` 格式），否则栈溢出卡死。
15. **UART 调试探针**：`probe_uart.cpp` 在收发路径上打印协议帧（hex），默认由 `main.cpp` 使能；心跳帧有专门精简打印。
16. **FPU 计算（2026-10-18 拆分，2026-11-05 挂 FreeRTOS）**：纯函数无调度依赖，节拍由调用方决定；全部 float（M4F 单精度，double 掉软浮点库）；`FpCalcOut_t` 为 packed，禁止取成员地址。`fp_calc.cpp` 已降为薄胶水，实际算法在 `include/calc/` + `src/fuction/calculate/*.c` 纯 C 模块（初版 5 个 attitude/battery/motion/pid/geo，后增 vehicle_model、csv_replay，2026-11-01/02 再增 abs_brake、stability_calc、wheel_speed_calc、speed_pi_calc，2026-11-08 增 hall_speed_calc，另有 `control/motion/cmd_motion_control.c`；`calc_guard.h` 提供有限性/限幅/斜率公共守卫）。`FP_CALC_ENABLE` = `OPEN_CALC_FP`（2026-11-15 起 =1）：正式链路下由 `mctl` 10ms 任务调 `fp_update()`；非正式链路用 `fp_task_start()` 静态任务包裹（已接管时返回 false 不重复建）。
17. **电机控制（motor）**：motorA=PD12 方向 GPIO + PD14（TIM4_CH3）PWM；motorB=PD13 方向 GPIO + PD15（TIM4_CH4）PWM；方向脚统一 **1=正转/0=反转或停**（与旧版互补对不同）；ADC 预留 PC4（**ADC1_IN14**，2026-11-08 修正原 IN15 笔误，IN15=PC5）；motorC 已撤销。FreeRTOS：每电机独立任务 + 命令队列（`xQueueOverwrite` 保最新帧），栈 192w 动态分配；`motorA_start()/motorB_start()` 仍未被 `setup()` 调用。**当前实际驱动路径（2026-11-15 起）**：`CMD_MOVE` → `uart_control_parse` → `cmd_motion_control_submit` → motorcontrol `mctl` 10ms 任务（`OPEN_CTRL_MAIN=1`）→ `motorA/B`；入口双保护 = 链路断或 CMD_MOVE 停发 1000ms（`OPEN_CTRL_CMD_TIMEOUT_MS`）即 `mc_apply(0,0,0)`。旧开环链路 `motor_test_on_move` 已关（`OPEN_CTRL_OPENLOOP=0`）；旧实现备份于 `motor.c.bak`/`motor.h.bak`。
18. **INA226 功率监测**：硬件 I2C1（PB8/PB9，地址 0x40），校准 CAL=0x03C5（R_SHUNT=0.1Ω，Current_LSB=0.05mA，实测修正值）；接口 bool+float。**未接入主循环**，需手动调用 `INA226_Init()`。`.c` 文件不可 include `swo.h`（C++ class），日志需上层 C++ 转发。
19. **USB MSC 只读 U 盘（2026-10-11 新增，2026-10-18 简化）**：SD 卡经 Type-C 暴露给 USB 主机，主机侧**恒只读**、固件侧可写，SDIO 总线由 `sd_bus` 二值信号量仲裁（固件 250ms / USB 20ms 超时，中断上下文非阻塞）。会话期固件写转 `LOG.TMP`，**锁状态只存 RAM（不再写 `LOCK.LCK`）**；空闲 3s **仅当写过 `LOG.TMP` 才合并**回主日志 **`LOG.BIN`**，**不再生成 `LOG.BAK`**（避免与主机读盘抢总线）；开机仅清理旧固件残留的 `LOCK.LCK`。`msc_read` **总线忙不计故障**，**连续 3 次真实读错**才锁存 FAULT。`sdio_sd.c` 关键修正：D0..D3 必须上拉、`ClockDiv=2`（12MHz）、4 位切换后禁调 `HAL_SD_InitCard()`、写后轮询卡回 TRANSFER。**`sd_lock_write()` 2026-11-01 已接入**：主日志改 `LOG.BIN`，主机空闲常开句柄直写（满 32 行或 1s 才 `f_sync`），会话期只进 2KB RAM 缓冲、结束统一落 `LOG.TMP` 再合并；`usb_msc_task` 每 1s 落 62B 定长 `sd_log_rec_t`（`static_assert` 断言 62B）。见 4.13。
20. **计算单元测试（2026-10-18，2026-11-15 更新）**：`pio test -e native`（Unity），`[env:native]` 只编译 `fuction/calculate` 下 12 个纯 C 模块 + `fuction/control/motion/cmd_motion_control.c`；11 个用例集 `test_calc_{attitude,battery,motion,pid,geo,vehicle,dataset,edge,abs,control,hall}`（2026-11-15 实测 123 用例全部通过），按套件覆盖点见本文 §7（`test/README` 尚缺 abs/control/hall 三套）；`[platformio] default_envs` 保证 `pio run` 不碰 native。
21. **控制算法与指令下发层（2026-11-01 新增，2026-11-15 接入主流程）**：`cmd_motion_control` 把 `CMD_MOVE` 四字段经有限性守卫 → ABS 点刹（`abs_brake`，反向/驻车触发，超时 `ABS_TIMEOUT` 撤力）→ 稳定 trim（`stability_calc`，IMU 失效/超龄立即归零）与堵转守卫 → 差速混控 → 左右占空；闭环变体 `_update_fb` 注入轮速走增量式 PI（`speed_pi_calc`，CMSIS-DSP `arm_pid_f32` 内核 + 静摩擦补偿/转向死区），轮速由 `wheel_speed_calc`（计数→线速度 + 一维卡尔曼）估计。2026-11-15 起 `OPEN_CTRL_MAIN=1`：由 motorcontrol `mctl` 10ms 任务实际调用（`OPEN_CTRL_OPENLOOP=0` 关闭旧开环）；增益/标定多为默认值待实测。见 4.14。
22. **SWO 日志**：`swo.h`/`swo.cpp` 提供 `Log`（Print 派生）输出到 TPIU/ITM，`setup()` 首行 `Log.begin(1000000)`；框架未定义 F4 TPIU，自行按 CMSIS 布局声明 `0xE0040000`。`Serial.begin(115200)` 保留给 USB CDC，勿用 `Log.begin(115200)` 复用以免重设 SWO 采样率。`.c` 文件不可 include `swo.h`。
23. **FreeRTOS 滴答与静态内存**：`src/freertos_tick_hook.c` 提供 `osSystickHandler()`（框架回调，`xTaskIncrementTick` + 悬起 PendSV）及静态分配下的 `vApplicationGetIdleTaskMemory` / `vApplicationGetTimerTaskMemory`；`vPortSetupTimerInterrupt()` 为空实现（由 Arduino core 拥有 SysTick 配置）。
24. **传感器接入与遗留问题（2026-11-05~15）**：①霍尔 A/B 正交测速（PD10/PD11，`hall_speed_calc` 纯 C + native 单测）与 PC4 电流检测（`power_adc`）已接入，但 `sensor_loop_start()` 在 `setup()` 中注释停用；②PC4 单路驱动电流实测**读数不稳定**（已加 64 次块平均/CR2 自校准/VREFINT 测 VDDA 仍不足），`OPEN_SENSOR_ADC_POWER=0` 关闭，PC4 释放；③安卓上位机 CMD_MOVE 实测频次仅 3-5Hz（帧间隔 ≤400ms），超时阈值取 1000ms；④**IMU 校验问题待查**（6df11d8 发现，未修复）；⑤电机控制间断问题已由 mc_step 双保护（链路断/1000ms 超时归零）解决。

---

*项目分析文档结束*
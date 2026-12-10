#include <Arduino.h>
#include <stdio.h>
extern "C" {
    #include "led_pwm.h"
}
extern "C" {
    #include "io.h"
}
extern "C" {
    #include "key.h"
}
extern "C" {
    #include "spi.h"
}
#include "timesync.h"
#include "system.h"
#include "probe_uart.h"
#include "swo.h"
#include "usb_msc.h"
#include "open_calc.h"
#include "calc/fp_calc.h"
#include "sensor_loop.h"
#if OPEN_CTRL_MAIN
#include "motorcontrol.h"
#endif
#define LOGIC_LED_D2  LED_ID_0
#define LOGIC_LED_D3  LED_ID_1

uint32_t last_heartbeat_time = 0;
uint8_t heartbeat_payload[2] = {0x01, 0x02};

void send_io_data(){
    if (HAL_GetTick() - last_heartbeat_time > 1000)
    {
        last_heartbeat_time = HAL_GetTick();
        io_SendPacket(CMD_HEARTBEAT, heartbeat_payload, 2);
    }
}

#define HB_STACK    256
#define LED_STACK   256
static StackType_t s_hb_stack[HB_STACK];
static StaticTask_t s_hb_tcb;
static StackType_t s_led_stack[LED_STACK];
static StaticTask_t s_led_tcb;

static void vIoRxTask(void *pvParameters)
{
    (void)pvParameters;
    for (;;) {
        io_RxHandler();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

static void vHeartbeatTask(void *pvParameters)
{
    (void)pvParameters;
    for (;;) {
        send_io_data();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void vLedTask(void *pvParameters)
{
    (void)pvParameters;
    for (;;) {
        led_blink();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void setup() {
    Log.begin(1000000);  // SWO 用 1MHz：ST-LINK/V2 在 2MHz 采样会丢字节（须与 launch.json swoFrequency 一致）
    BSP_LED_Init();
    Serial.begin(115200);  // ponytail: 原为 Log.begin(115200)，会把 SWO 波特率重设为 ~115kHz 导致 st-trace 全错包
    probe_uart_init();
    probe_uart_set_enable(true);
    IO_Init();
    MX_DMA_Init();   // SPI2 DMA NVIC init
    MX_SPI2_Init();  // SPI2 + DMA init
    keyInit();
    MX_RTC_Init();
    time_sync();
    Log.println("System Init: Arduino Logic Layer -> HAL Driver");
    Log.println("SWO Log Online");

    xTaskCreateStatic(vIoRxTask, "io_rx", IO_RX_STACK, NULL, 2, s_io_rx_stack, &s_io_rx_tcb);
    xTaskCreateStatic(vHeartbeatTask, "hb", HB_STACK, NULL, 1, s_hb_stack, &s_hb_tcb);
    xTaskCreateStatic(vLedTask, "led", LED_STACK, NULL, 1, s_led_stack, &s_led_tcb);

    // SPI 任务：发送优先级 1（与心跳同级），链路监视放后台最低
    xTaskCreateStatic(vSpiSendTask, "spi_tx", SPI_TX_STACK, NULL, 1, s_spi_tx_stack, &s_spi_tx_tcb);
    xTaskCreateStatic(vSpiMonTask, "spi_mon", SPI_MON_STACK, NULL, 0, s_spi_mon_stack, &s_spi_mon_tcb);

    spi_received_start();  // 开机启动 SPI 传感器数据接收（60Hz）
    fp_task_start();       // FPU 计算包裹任务（静态栈 1KB；开关全关时内部只自增 frame_seq）
    // spi_test_start();      // 开机启动 SPI 回环测试

#if OPEN_CTRL_MAIN
    /* 正式链路: CMD_MOVE → cmd_motion_control → 10ms 任务直写 motorA/B(/C)
     * 静态栈, 不占 24KB heap; 必须在 uart_control_start 之前初始化状态机 */
    motorcontrol_start();
#endif
    uart_control_start();  // 开机启动 UART 控制指令拆解任务
    usb_msc_start_task();  // Type-C MSC：SD 映射为只读可移动磁盘（独立任务，非主循环）
    // sensor_loop_start();   // 临时传感器入口: PD10/PD11 霍尔 (独立任务)
    vTaskStartScheduler();
}

void loop() {
}
#include "io.h"

static TaskHandle_t io_task_handle1 = NULL;
static TaskHandle_t uart_link_task_handle = NULL;
static bool s_io_hw_inited_stm32 = false;
static bool s_io_stack_started_stm32 = false;
SemaphoreHandle_t io_send_mutex = NULL;
#define ENABLE_STM32_STARTUP_TEST 0

extern void io_ProcessRxData(void);
extern void Task_UartLinkMonitor(void *pvParameters);

void app_main_io_send_stm32(void)
{
    // 1. 准备数据
    const char *msg = "Message from Send Func";
    shared_data.data_len = strlen(msg);
    memcpy(shared_data.buffer, msg, shared_data.data_len);
    shared_data.buffer[shared_data.data_len] = '\0'; // 添加结束符

    printf("[Send Func] Prepared data: %s\n", (char *)shared_data.buffer);

    // 2. 拉高电平，通知对方
    gpio_set_level(TX_SIGNAL_PIN, 1);
    // 3. 发送数据到串口
    io_SendPacket_Min(0x01, shared_data.buffer, (uint16_t)shared_data.data_len);
    
    printf("[Send Func] Data sent via UART.\n");

    // 4. 拉低电平，结束传输
    gpio_set_level(TX_SIGNAL_PIN, 0);
    
    // 更新共享状态
    shared_data.transfer_done = true;
}
void io_hardware_init_stm32(void)
{
    if (io_send_mutex == NULL) {
        io_send_mutex = xSemaphoreCreateMutex();
    }

    if (s_io_hw_inited_stm32) {
        printf("[IO STM32] Hardware already initialized, skip.\n");
        return;
    }

    // 1. 初始化 UART
    uart_config_t uart_config = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };

    // 检查驱动是否已安装，防止重复初始化报错
    if (uart_is_driver_installed(UART_NUM_STM32) == false) {
        uart_driver_install(UART_NUM_STM32, 1024 * 2, 1024 * 2, 0, NULL, 0);
    }

    uart_param_config(UART_NUM_STM32, &uart_config);
    uart_set_pin(UART_NUM_STM32, TX_DATA_PIN_STM32, RX_DATA_PIN_STM32, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

    // 2. 初始化 GPIO
    gpio_reset_pin(TX_SIGNAL_PIN);
    gpio_set_direction(TX_SIGNAL_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(TX_SIGNAL_PIN, 0);

    gpio_reset_pin(RX_SIGNAL_PIN);
    gpio_set_direction(RX_SIGNAL_PIN, GPIO_MODE_INPUT);
    gpio_set_pull_mode(RX_SIGNAL_PIN, GPIO_PULLDOWN_ONLY);

    // 3. 初始化共享变量
    shared_data.transfer_done = false;
    shared_data.data_len = 0;

    s_io_hw_inited_stm32 = true;
    
    printf("IO Hardware Initialized.\n");
}

static void io_task_runner(void *pvParameters)
{
    printf("[Task] IO Task Started. Running for 3 seconds...\n");

    int64_t start_time = esp_timer_get_time();
    
    while ((esp_timer_get_time() - start_time) < 3000000)
    {
        // STM32 通道优先走当前发送函数；原测试接收函数暂时保留。
        app_main_io_send_stm32();
        vTaskDelay(pdMS_TO_TICKS(50));
        io_ProcessRxData();
        vTaskDelay(pdMS_TO_TICKS(500)); 
    }

    printf("[Task] 3 seconds finished. Task self-deleting.\n");
    io_task_handle1 = NULL;
    vTaskDelete(NULL);
}

void app_main1_stm32(void)
{
    if (s_io_stack_started_stm32) {
        printf("[IO STM32] IO stack already started, skip.\n");
        return;
    }

    if (uart_link_task_handle == NULL) {
        BaseType_t linkTaskCreated = xTaskCreate(
            Task_UartLinkMonitor,
            "UART_Link_Monitor",
            2048,
            NULL,
            tskIDLE_PRIORITY + 3,
            &uart_link_task_handle
        );

        if (linkTaskCreated != pdPASS) {
            printf("[Error] Failed to create UART link monitor task!\n");
            uart_link_task_handle = NULL;
            return;
        }
    }

    s_io_stack_started_stm32 = true;

#if ENABLE_STM32_STARTUP_TEST
    if (io_task_handle1 != NULL) {
        printf("[Warn] IO Task is already running!\n");
        return;
    }

    BaseType_t xReturned = xTaskCreate(
        io_task_runner,
        "IO_Loop_Task",
        4096,
        NULL,
        tskIDLE_PRIORITY + 1,
        &io_task_handle1
    );

    if (xReturned == pdPASS) {
        printf("[CMD] STM32 startup test task created.\n");
    } else {
        printf("[Error] Failed to create STM32 startup test task!\n");
    }
#else
    printf("[IO STM32] Startup test disabled. Passive RX/HB only.\n");
#endif
}

void io_send_data(uint8_t cmd, uint8_t *data, uint16_t len)
{
    if (io_send_mutex == NULL) {
        return;
    }
    if (data != NULL && (len == 0 || len > 1024)) { 
        return;
    }
    if (xSemaphoreTake(io_send_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        printf("[Warn] IO send busy, dropped this packet.\n");
        return;
    }
    if (data != NULL && len > 0) {
        memcpy(shared_data.buffer, data, len);
    }
    shared_data.data_len = len;
    
    gpio_set_level(TX_SIGNAL_PIN, 1);
    io_SendPacket_Min(cmd, shared_data.buffer, len); // 底层打包函数会处理好 len=0 的情况
    gpio_set_level(TX_SIGNAL_PIN, 0);
    
    shared_data.transfer_done = true;
    xSemaphoreGive(io_send_mutex);
}
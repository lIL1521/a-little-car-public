#include "io.h"

#include "esp_timer.h" // 必须包含，用于计时

SharedData_t shared_data = {
    .buffer = {0},
    .data_len = 0,
    .transfer_done = false
};

static TaskHandle_t io_task_handle = NULL;
static bool s_io_test_hw_inited = false;

static bool io_test_entry_weak_init(void)
{
    if (s_io_test_hw_inited) {
        return true;
    }

    // 弱整合：仅在未安装驱动时才初始化，避免重复安装报错。
    if (!uart_is_driver_installed(UART_NUM)) {
        uart_config_t uart_config = {
            .baud_rate = 115200,
            .data_bits = UART_DATA_8_BITS,
            .parity = UART_PARITY_DISABLE,
            .stop_bits = UART_STOP_BITS_1,
            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
            .source_clk = UART_SCLK_APB,
        };

        esp_err_t err = uart_driver_install(UART_NUM, 1024 * 2, 1024 * 2, 0, NULL, 0);
        if (err != ESP_OK) {
            printf("[IO TEST] uart_driver_install failed: %d\n", (int)err);
            return false;
        }

        err = uart_param_config(UART_NUM, &uart_config);
        if (err != ESP_OK) {
            printf("[IO TEST] uart_param_config failed: %d\n", (int)err);
            return false;
        }

        err = uart_set_pin(UART_NUM, TX_DATA_PIN, RX_DATA_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        if (err != ESP_OK) {
            printf("[IO TEST] uart_set_pin failed: %d\n", (int)err);
            return false;
        }
    }

    gpio_reset_pin(TX_SIGNAL_PIN);
    gpio_set_direction(TX_SIGNAL_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(TX_SIGNAL_PIN, 0);

    gpio_reset_pin(RX_SIGNAL_PIN);
    gpio_set_direction(RX_SIGNAL_PIN, GPIO_MODE_INPUT);
    gpio_set_pull_mode(RX_SIGNAL_PIN, GPIO_PULLDOWN_ONLY);

    shared_data.transfer_done = false;
    shared_data.data_len = 0;
    s_io_test_hw_inited = true;
    return true;
}

void app_main_io_send(void)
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
    uart_write_bytes(UART_NUM, shared_data.buffer, shared_data.data_len);
    uart_wait_tx_done(UART_NUM, pdMS_TO_TICKS(100));
    
    printf("[Send Func] Data sent via UART.\n");

    // 4. 拉低电平，结束传输
    gpio_set_level(TX_SIGNAL_PIN, 0);
    
    // 更新共享状态
    shared_data.transfer_done = true;
}

// void io_hardware_init(void)
// {
//     // 1. 初始化 UART
//     uart_config_t uart_config = {
//         .baud_rate = 115200,
//         .data_bits = UART_DATA_8_BITS,
//         .parity = UART_PARITY_DISABLE,
//         .stop_bits = UART_STOP_BITS_1,
//         .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
//         .source_clk = UART_SCLK_APB,
//     };

//     // 检查驱动是否已安装，防止重复初始化报错
//     if (uart_is_driver_installed(UART_NUM) == false) {
//         uart_driver_install(UART_NUM, 1024 * 2, 1024 * 2, 0, NULL, 0);
//     }

//     uart_param_config(UART_NUM, &uart_config);
//     uart_set_pin(UART_NUM, TX_DATA_PIN, RX_DATA_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

//     // 2. 初始化 GPIO
//     gpio_reset_pin(TX_SIGNAL_PIN);
//     gpio_set_direction(TX_SIGNAL_PIN, GPIO_MODE_OUTPUT);
//     gpio_set_level(TX_SIGNAL_PIN, 0);

//     gpio_reset_pin(RX_SIGNAL_PIN);
//     gpio_set_direction(RX_SIGNAL_PIN, GPIO_MODE_INPUT);
//     gpio_set_pull_mode(RX_SIGNAL_PIN, GPIO_PULLDOWN_ONLY);

//     // 3. 初始化共享变量
//     shared_data.transfer_done = false;
//     shared_data.data_len = 0;
    
//     printf("IO Hardware Initialized.\n");
// }

// 2. 业务逻辑函数：被 BLE 指令调用，限时运行3秒
static void io_task_runner(void *pvParameters)
{
    printf("[Task] IO Task Started. Running for 3 seconds...\n");

    int64_t start_time = esp_timer_get_time();
    
    while ((esp_timer_get_time() - start_time) < 3000000)
    {
        app_main_io_send();
        vTaskDelay(pdMS_TO_TICKS(50));
        app_main_io_received();
        vTaskDelay(pdMS_TO_TICKS(500)); 
    }

    printf("[Task] 3 seconds finished. Task self-deleting.\n");
    io_task_handle = NULL;
    vTaskDelete(NULL);
}

void app_main1(void)
{
    if (uart_is_driver_installed(UART_NUM_STM32)) {
        printf("[Warn] Legacy IO test blocked: UART_NUM_STM32 is active, avoid port conflict.\n");
        return;
    }

    if (!io_test_entry_weak_init()) {
        printf("[Error] IO test weak init failed!\n");
        return;
    }

    if (io_task_handle != NULL) {
        printf("[Warn] IO Task is already running!\n");
        return;
    }

    BaseType_t xReturned = xTaskCreate(
        io_task_runner,      // 任务函数
        "IO_Loop_Task",      // 任务名称
        4096,                // 堆栈大小
        NULL,                // 不需要传参
        tskIDLE_PRIORITY + 1,// 优先级 (比空闲稍高)
        &io_task_handle      // 获取句柄
    );

    if (xReturned == pdPASS) {
        printf("[CMD] Task created successfully.\n");
    } else {
        printf("[Error] Failed to create task!\n");
    }
}
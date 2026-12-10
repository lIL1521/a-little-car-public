#include "spi.h"
#include <string.h>
#include "io.h"

/* ponytail: .c 无法包含 swo.h（内含 C++ 类），日志经 C 桥接走统一 Log 通道
   （定义在 src/swo/swo.cpp，即 LOG_PRINTF 的 C 版）。 */
extern void log_printf(const char *format, ...);

// HAL 标准错误处理（Arduino STM32 框架未提供此弱函数，手动补充）
// ponytail: 运行时 SPI 外设可能处于坏态（ESP32 多次离线后 SPI abort 残留），
// 此时 HAL_SPI_Init 在 SPI_SetRole 中可能失败；不允许永久卡死，5s 后复位。
#undef Error_Handler   // 框架 stm32_def.h 已将其定义为零参宏，先解除再定义本地实现
void Error_Handler(void)
{
    /* 若在调度器启动前调用，无法复位，保持 trap */
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) {
        while (1) { /* trap */ }
    }
    /* 运行时：记录故障，5s 后系统复位 */
    uint32_t entry = HAL_GetTick();
    while (1) {
        if (HAL_GetTick() - entry > 5000U) {
            HAL_NVIC_SystemReset();
        }
    }
}

// ---- 外设句柄 ----
SPI_HandleTypeDef hspi2;
DMA_HandleTypeDef hdma_spi2_tx;
DMA_HandleTypeDef hdma_spi2_rx;

// ---- FreeRTOS 同步对象 ----
SemaphoreHandle_t xSpiTxDmaSem = NULL;
SemaphoreHandle_t xSpiRxDmaSem = NULL;
QueueHandle_t    xSpiTxQueue   = NULL;

// ---- DMA 缓冲区（全局共享，每次传输覆盖）----
static uint8_t spi_tx_buf[SPI_BUF_SIZE];
static uint8_t spi_rx_buf[SPI_BUF_SIZE];

// ---- 当前角色 ----
static SpiRole_t s_current_role = SPI_ROLE_MASTER_RX;

// ======================================================================
//  链路健康状态机
// ======================================================================
static SpiLinkState_t s_link_state           = SPI_LINK_HEALTHY;
static uint32_t       s_consecutive_failures = 0;
static TickType_t     s_last_failure_tick    = 0;

#define SPI_MAX_CONSECUTIVE_FAILURES  3       // 连续失败阈值（≥此值进入 DOWN）
#define SPI_DEGRADED_THRESHOLD        1       // ≥此值进入 DEGRADED
#define SPI_RECOVERY_COOLDOWN_TICKS   pdMS_TO_TICKS(5000)  // 恢复冷却 5s

// ---- 超时配置：主/从模式差异 ----
#define SPI_MASTER_TIMEOUT_MS   1000   // 主机：1s，自己控时钟，超时即异常
#define SPI_SLAVE_TIMEOUT_MS    5000   // 从机：5s，等待外部主机时钟，容许较长

/* 清除信号量残留（中止 DMA 后回调可能已触发） */
static void spi_clear_semaphores(void)
{
    xSemaphoreTake(xSpiTxDmaSem, 0);
    xSemaphoreTake(xSpiRxDmaSem, 0);
}

/* 中止当前传输 + 清信号量 */
static void spi_abort_and_clear(void)
{
    HAL_SPI_Abort(&hspi2);
    HAL_GPIO_WritePin(SPI_CS_GPIO_PORT, SPI_CS_PIN, GPIO_PIN_SET);  // ponytail: CS 拉高释放从机
    spi_clear_semaphores();
}

/* 记录一次失败，更新链路状态机 */
static void spi_record_failure(void)
{
    s_consecutive_failures++;
    s_last_failure_tick = xTaskGetTickCount();

    if (s_consecutive_failures >= SPI_MAX_CONSECUTIVE_FAILURES)
        s_link_state = SPI_LINK_DOWN;
    else if (s_consecutive_failures >= SPI_DEGRADED_THRESHOLD)
        s_link_state = SPI_LINK_DEGRADED;
}

/* 记录一次成功，复位健康状态 */
static void spi_record_success(void)
{
    s_consecutive_failures = 0;
    s_link_state = SPI_LINK_HEALTHY;
}

// ======================================================================
//  初始化
// ======================================================================

void MX_DMA_Init(void)
{
    __HAL_RCC_DMA1_CLK_ENABLE();

    HAL_NVIC_SetPriority(DMA1_Stream4_IRQn, 5, 0); // SPI2_TX
    HAL_NVIC_EnableIRQ(DMA1_Stream4_IRQn);

    HAL_NVIC_SetPriority(DMA1_Stream3_IRQn, 5, 0); // SPI2_RX
    HAL_NVIC_EnableIRQ(DMA1_Stream3_IRQn);
}

void MX_SPI2_Init(void)
{
    hspi2.Instance = SPI2;
    hspi2.Init.Mode = SPI_MODE_MASTER;
    hspi2.Init.Direction = SPI_DIRECTION_2LINES;
    hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
    hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
    hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
    /* ponytail: SPI_PHASE_1EDGE=CPHA=0 → Mode0，与 ESP32 从机 .mode=0 一致。
       注释曾误写为 CPHA=1，实际 HAL 宏定义: 1EDGE=CPHA=0, 2EDGE=CPHA=1。 */
    hspi2.Init.NSS = SPI_NSS_SOFT;
    hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16; /* 42MHz/2=21MHz。HSPI IO_MUX 直连。当前对于esp32为安全时钟*/
    hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
    hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
    hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    hspi2.Init.CRCPolynomial = 10;
    if (HAL_SPI_Init(&hspi2) != HAL_OK)
        Error_Handler();

    xSpiTxDmaSem = xSemaphoreCreateBinary();
    xSpiRxDmaSem = xSemaphoreCreateBinary();
    xSpiTxQueue  = xQueueCreate(4, sizeof(SpiRequest_t));

    s_current_role = SPI_ROLE_MASTER_RX;
    s_link_state   = SPI_LINK_HEALTHY;
    s_consecutive_failures = 0;
}

// ======================================================================
//  HAL MSP 回调：初始化 GPIO / DMA / 时钟
// ======================================================================
void HAL_SPI_MspInit(SPI_HandleTypeDef* spiHandle)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    if (spiHandle->Instance != SPI2) return;

    __HAL_RCC_SPI2_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* PB12(CS) → GPIO 推挽输出（软件 CS，帧间拉高释放从机）
     * ponytail: 从模式下应配置为输入，待SPI_ROLE_SLAVE_TX实际使用时更新 */
    GPIO_InitStruct.Pin       = GPIO_PIN_12;
    GPIO_InitStruct.Mode      = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull      = GPIO_NOPULL;
    GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);  // CS 高（空闲态）

    /* PB13(SCK) PB15(MOSI) → AF5 */
    GPIO_InitStruct.Pin       = GPIO_PIN_13 | GPIO_PIN_15;
    GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull      = GPIO_NOPULL;
    GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    /* PB14(MISO) → AF5 + 开漏。开漏模式下输出驱动只拉低不拉高，
       不会与 ESP32 从机的 MISO 高电平输出对撞。SPI 外设 MISO 为空闲高态，
       开漏晶体管截止，MISO 完全由 ESP32 控制。
       ponytail: 实测 AF_PP 与 ESP32 输出对撞导致数据污染，AF_OD 解决。 */
    GPIO_InitStruct.Pin       = GPIO_PIN_14;
    GPIO_InitStruct.Mode      = GPIO_MODE_AF_OD;
    GPIO_InitStruct.Pull      = GPIO_NOPULL;
    GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    /* DMA TX: Stream4, Channel0 */
    hdma_spi2_tx.Instance                 = DMA1_Stream4;
    hdma_spi2_tx.Init.Channel             = DMA_CHANNEL_0;
    hdma_spi2_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    hdma_spi2_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_spi2_tx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_spi2_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_spi2_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_spi2_tx.Init.Mode                = DMA_NORMAL;
    hdma_spi2_tx.Init.Priority            = DMA_PRIORITY_MEDIUM;
    HAL_DMA_Init(&hdma_spi2_tx);
    __HAL_LINKDMA(spiHandle, hdmatx, hdma_spi2_tx);

    /* DMA RX: Stream3, Channel0 */
    hdma_spi2_rx.Instance                 = DMA1_Stream3;
    hdma_spi2_rx.Init.Channel             = DMA_CHANNEL_0;
    hdma_spi2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma_spi2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_spi2_rx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_spi2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_spi2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_spi2_rx.Init.Mode                = DMA_NORMAL;
    hdma_spi2_rx.Init.Priority            = DMA_PRIORITY_MEDIUM;
    HAL_DMA_Init(&hdma_spi2_rx);
    __HAL_LINKDMA(spiHandle, hdmarx, hdma_spi2_rx);
}

// ======================================================================
//  HAL MSP 反初始化回调：角色切换 / 恢复时完整释放资源
//  （修复 #3：原缺失此回调，导致 GPIO/DMA/NSS 残留）
// ======================================================================
void HAL_SPI_MspDeInit(SPI_HandleTypeDef* spiHandle)
{
    if (spiHandle->Instance != SPI2) return;

    /* 先停 DMA，再关 SPI 时钟 */
    HAL_DMA_DeInit(&hdma_spi2_tx);
    HAL_DMA_DeInit(&hdma_spi2_rx);

    __HAL_RCC_SPI2_CLK_DISABLE();

    /* PB12~PB15 复位为模拟输入（最低功耗安全态），下次 MspInit 会重新配置 */
    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15);
}

// ======================================================================
//  角色切换（运行时）
// ======================================================================
void SPI_SetRole(SpiRole_t role)
{
    if (role == s_current_role)
        return;

    SpiRole_t saved_role = s_current_role;

    /* HAL_SPI_DeInit → 内部调用 HAL_SPI_MspDeInit 释放 GPIO/DMA */
    if (HAL_SPI_DeInit(&hspi2) != HAL_OK) {
        /* ponytail: 反初始化失败通常是 SPI 外设状态异常（ESP32 多次离线
           后 abort 残留），强制复位比永久卡死更安全 */
        HAL_NVIC_SystemReset();
        return;
    }

    if (role == SPI_ROLE_MASTER_RX)
    {
        hspi2.Init.Mode = SPI_MODE_MASTER;
        hspi2.Init.NSS  = SPI_NSS_SOFT;   // ponytail: CS 由 GPIO 软件控制
    }
    else
    {
        hspi2.Init.Mode = SPI_MODE_SLAVE;
        hspi2.Init.NSS  = SPI_NSS_HARD_INPUT;  // 从模式由外部主机驱动 CS
    }

    /* HAL_SPI_Init → 内部调用 HAL_SPI_MspInit 重新配置 GPIO/DMA */
    if (HAL_SPI_Init(&hspi2) != HAL_OK) {
        /* ponytail: 初始化失败不回退到 Error_Handler 永久卡死；
           尝试恢复旧角色，若也失败则系统复位 */
        hspi2.Init.Mode = (saved_role == SPI_ROLE_MASTER_RX)
                            ? SPI_MODE_MASTER : SPI_MODE_SLAVE;
        hspi2.Init.NSS  = (saved_role == SPI_ROLE_MASTER_RX)
                            ? SPI_NSS_SOFT : SPI_NSS_HARD_INPUT;
        if (HAL_SPI_Init(&hspi2) != HAL_OK) {
            HAL_NVIC_SystemReset();
        }
        return;
    }

    s_current_role = role;
}

// ======================================================================
//  DMA 中断回调
// ======================================================================
/* ponytail: HAL_SPI_TransmitReceive_DMA 内部将 TX DMA callback 置 NULL，
   RX DMA 完成时调用的是 HAL_SPI_TxRxCpltCallback 而非单独的 TxCplt/RxCplt。
   所以必须在此回调中同时给出两个信号量，否则 spi_do_transfer 永久超时。 */
void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xSemaphoreGiveFromISR(xSpiTxDmaSem, &xHigherPriorityTaskWoken);
    xSemaphoreGiveFromISR(xSpiRxDmaSem, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

/* 以下回调在单独发送/接收时使用（当前未使用，保留备用） */
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xSemaphoreGiveFromISR(xSpiTxDmaSem, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void HAL_SPI_RxCpltCallback(SPI_HandleTypeDef *hspi)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xSemaphoreGiveFromISR(xSpiRxDmaSem, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void DMA1_Stream4_IRQHandler(void) { HAL_DMA_IRQHandler(&hdma_spi2_tx); }
void DMA1_Stream3_IRQHandler(void) { HAL_DMA_IRQHandler(&hdma_spi2_rx); }


static bool spi_do_transfer(const uint8_t *tx_data, uint16_t len, TickType_t timeout)
{
    memcpy(spi_tx_buf, tx_data, len);

    HAL_GPIO_WritePin(SPI_CS_GPIO_PORT, SPI_CS_PIN, GPIO_PIN_RESET);  // ponytail: CS 拉低选中从机

    /* ponytail: CS→SCK 建立时间：拉低 CS 后等待 ~1µs 再启时钟，
       确保从机有充足时间准备首 bit 数据。@168MHz 经验值。 */
    { volatile uint32_t _cs_delay = 200; while (_cs_delay--) __NOP(); }

    if (HAL_SPI_TransmitReceive_DMA(&hspi2, spi_tx_buf, spi_rx_buf, len) != HAL_OK)
    {
        HAL_GPIO_WritePin(SPI_CS_GPIO_PORT, SPI_CS_PIN, GPIO_PIN_SET);
        return false;
    }

    BaseType_t tx_ok = xSemaphoreTake(xSpiTxDmaSem, timeout);
    BaseType_t rx_ok = xSemaphoreTake(xSpiRxDmaSem, timeout);

    if (tx_ok != pdTRUE || rx_ok != pdTRUE)
    {
        spi_abort_and_clear();
        HAL_GPIO_WritePin(SPI_CS_GPIO_PORT, SPI_CS_PIN, GPIO_PIN_SET);
        return false;
    }

    HAL_GPIO_WritePin(SPI_CS_GPIO_PORT, SPI_CS_PIN, GPIO_PIN_SET);  // ponytail: CS 拉高释放从机
    return true;
}


void vSpiSendTask(void *pvParameters)
{
    (void)pvParameters;
    /* ponytail: SpiRequest_t ~2058B, 栈仅 256w(1024B), 必须 static 防溢出 */
    static SpiRequest_t req;

    for (;;)
    {
        /* 阻塞等待请求（若链路 DOWN 则先等待恢复） */
        if (s_link_state == SPI_LINK_DOWN)
        {
            /* 链路断开：丢弃队列中所有请求 */
            while (xQueueReceive(xSpiTxQueue, &req, 0) == pdPASS)
            {
                if (req.rx_callback)
                    req.rx_callback(SPI_STATUS_ERR_LINK_DOWN, NULL, 0);
            }
            /* 冷却期满后自动恢复，无需外部触发 */
            if (xTaskGetTickCount() - s_last_failure_tick >= SPI_RECOVERY_COOLDOWN_TICKS)
            {
                SPI_RequestRecovery();
                continue;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (xQueueReceive(xSpiTxQueue, &req, portMAX_DELAY) != pdPASS)
            continue;

        /* 入队后再次检查链路状态（可能在等待期间变为 DOWN） */
        if (s_link_state == SPI_LINK_DOWN)
        {
            if (req.rx_callback)
                req.rx_callback(SPI_STATUS_ERR_LINK_DOWN, NULL, 0);
            continue;
        }

        /* 长度校验 */
        if (req.len > SPI_BUF_SIZE) req.len = SPI_BUF_SIZE;
        if (req.len == 0)
        {
            if (req.rx_callback)
                req.rx_callback(SPI_STATUS_OK, NULL, 0);
            continue;
        }

        /* 角色切换 */
        SPI_SetRole(req.role);

        /* 选择超时与重试策略 */
        TickType_t timeout;
        bool       is_slave;
        if (req.role == SPI_ROLE_SLAVE_TX)
        {
            timeout   = pdMS_TO_TICKS(SPI_SLAVE_TIMEOUT_MS);
            is_slave  = true;
        }
        else
        {
            timeout   = pdMS_TO_TICKS(SPI_MASTER_TIMEOUT_MS);
            is_slave  = false;
        }

        /* 执行传输（从机模式失败后自动重试） */
        bool success = false;
        for (;;)
        {
            success = spi_do_transfer(req.tx_data, req.len, timeout);

            if (success)
                break;  // 成功

            /* 失败：记录并判断是否继续重试 */
            spi_record_failure();

            if (s_link_state == SPI_LINK_DOWN)
                break;  // 达到故障阈值，退出重试

            if (!is_slave)
                break;  // 主机模式不重试，单次超时即返回错误

            /* 从机模式：可能是主机尚未发起时钟，继续重试 */
        }

        if (success)
        {
            spi_record_success();
            /* 回调前将 rx 数据拷入请求自带的缓冲区，消除覆盖风险 */
            memcpy(req._rx_copy, spi_rx_buf, req.len);
            if (req.rx_callback)
                req.rx_callback(SPI_STATUS_OK, req._rx_copy, req.len);
        }
        else
        {
            SpiStatus_t err = (s_link_state == SPI_LINK_DOWN)
                                ? SPI_STATUS_ERR_LINK_DOWN
                                : SPI_STATUS_ERR_TIMEOUT;
            if (req.rx_callback)
                req.rx_callback(err, NULL, 0);
        }
    }
}


/* 链路监视任务: 不参与任何收发, 只轮询状态并在变化时打印 */
void vSpiMonTask(void *pvParameters)
{
    (void)pvParameters;
    SpiLinkState_t last_state = SPI_LINK_HEALTHY;

    for (;;)
    {
        SpiLinkState_t cur = SPI_GetLinkState();

        if (cur != last_state)
        {
            static const char *const names[] = {
                [SPI_LINK_HEALTHY]  = "HEALTHY",
                [SPI_LINK_DEGRADED] = "DEGRADED",
                [SPI_LINK_DOWN]     = "DOWN",
            };
            log_printf("[SPI] Link: %s -> %s\n",
                       names[last_state], names[cur]);
            last_state = cur;
        }

        /* ponytail: 预留钩子 — 可在此通知上层或切换指示灯 */

        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

// ======================================================================
//  公共 API
// ======================================================================

/* 异步入队（非阻塞 / 限时阻塞） */
SpiStatus_t SPI_SendAsync(const SpiRequest_t *req, TickType_t timeout)
{
    if (xSpiTxQueue == NULL)
        return SPI_STATUS_ERR_LINK_DOWN;  // 未初始化

    if (s_link_state == SPI_LINK_DOWN)
        return SPI_STATUS_ERR_LINK_DOWN;

    if (xQueueSend(xSpiTxQueue, req, timeout) != pdPASS)
        return SPI_STATUS_ERR_QUEUE_FULL;

    return SPI_STATUS_OK;
}

/* 链路健康查询 */
SpiLinkState_t SPI_GetLinkState(void)
{
    return s_link_state;
}

bool SPI_IsLinkHealthy(void)
{
    return (s_link_state == SPI_LINK_HEALTHY);
}

/* 外部恢复：完整重建 SPI 外设并复位链路状态 */
void SPI_RequestRecovery(void)
{
    /* 1. 中止当前传输 */
    spi_abort_and_clear();

    /* 1b. 清除 DMA 残留中断标志，防止多次 recovery 后中断风暴 */
    /* ponytail: SPI2_TX=Stream4(HIFCR bit0~5), SPI2_RX=Stream3(LIFCR bit18~23) */
    /* 跳过各 Stream 的 reserved bit(bit1/bit7/bit13/bit19)，只清有效位 */
    DMA1->LIFCR = (1UL << 18) | (1UL << 20) | (1UL << 21) | (1UL << 22) | (1UL << 23);  // Stream3
    DMA1->HIFCR = (1UL <<  0) | (1UL <<  2) | (1UL <<  3) | (1UL <<  4) | (1UL <<  5);  // Stream4

    /* 2. 完全反初始化（含 GPIO / DMA / 时钟） */
    HAL_SPI_DeInit(&hspi2);  // → HAL_SPI_MspDeInit

    /* 3. 清空发送队列中所有积压请求 */
    /* ponytail: static 避免 ~2KB 栈溢出（SPI_TX_STACK=256w=1024B） */
    static SpiRequest_t s_discard;
    while (xQueueReceive(xSpiTxQueue, &s_discard, 0) == pdPASS)
    {
        if (s_discard.rx_callback)
            s_discard.rx_callback(SPI_STATUS_ERR_LINK_DOWN, NULL, 0);
    }

    /* 4. 以当前角色重新初始化 */
    SpiRole_t saved_role = s_current_role;
    s_current_role = (SpiRole_t)(-1);  // 强制 SPI_SetRole 执行完整初始化
    SPI_SetRole(saved_role);

    /* 5. 复位健康状态 */
    s_consecutive_failures = 0;
    s_link_state = SPI_LINK_HEALTHY;
}
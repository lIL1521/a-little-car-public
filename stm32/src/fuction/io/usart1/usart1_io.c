#include "io.h"
#include <string.h>
#include "led_pwm.h"

// 使用 Arduino STM32 框架的 UART wrapper：
// - 框架已强定义 USART1_IRQHandler / HAL_UART_*Callback
// - 若直接用“裸”UART_HandleTypeDef，会导致框架 callback 的 container_of 解引用非法地址
// 因此这里创建 serial_t 对象，让框架回调可安全进入，并把 tx_callback 作为我们续传入口。
#include "uart.h"

static void io_ErrorHandler(void);

static serial_t s_io_uart1;
static UART_HandleTypeDef *io_Uart1Handle(void) { return &s_io_uart1.handle; }
DMA_HandleTypeDef hdma_usart1_rx;  
DMA_HandleTypeDef hdma_usart1_tx;  

volatile uint8_t Uart_RxData = 0;        
volatile uint8_t Uart_TxData = 0;        
volatile uint8_t System_Error_Flag = 0;  
volatile uint8_t Uart_Tx_RetryFlag = 0;  
volatile uint8_t Uart_Connected_Flag = 0;
volatile uint8_t Uart_RxBuffer[UART_RX_BUF_SIZE];

static volatile bool rx_data_ready = false;  
static volatile uint8_t tx_retry_count = 0;  
static volatile uint16_t rx_read_ptr = 0;

static void io_MonitorBlink(void);
static void io_Uart1RxCallback(serial_t *obj);
static int  io_Uart1TxCallback(serial_t *obj);
static void io_Uart1CheckErrors(void);
static bool io_Uart1CheckTxStuck(void);

// ---------------- UART1 TX (DMA, async) ----------------
// 说明：
// - HAL_UART_Transmit_DMA 在 DMA 完成后会开启 UART TC 中断收尾，因此必须启用 USART1_IRQn。
// - 发送API只负责把数据拷贝到内部环形缓冲区并触发发送，不在任务中等待完成。
#define IO_UART1_TX_RING_SIZE 256U
static uint8_t s_uart1_tx_ring[IO_UART1_TX_RING_SIZE];
static volatile uint16_t s_uart1_tx_head = 0;
static volatile uint16_t s_uart1_tx_tail = 0;
static volatile uint16_t s_uart1_tx_count = 0;
static volatile uint16_t s_uart1_tx_dma_len = 0;
static volatile bool s_uart1_tx_dma_active = false;

/* ---- 链路监控 ---- */
static volatile uint32_t   s_uart1_tx_dma_start_tick = 0;  // TX DMA 启动时刻（看门狗用）
static volatile uint32_t   s_uart1_error_count = 0;         // UART 连续错误计数
#define IO_UART1_TX_DMA_TIMEOUT_MS  2000U   // TX DMA 卡死超时阈值
#define IO_UART1_MAX_ERROR_COUNT    5U      // 连续错误阈值（超此值强制复位）

static void io_Uart1Recover(void);  // 前向声明

static inline uint32_t io_IrqLock(void)
{
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  return primask;
}

static inline void io_IrqUnlock(uint32_t primask)
{
  __set_PRIMASK(primask);
}

static uint16_t io_Uart1Tx_ContigLenLocked(void)
{
  if (s_uart1_tx_count == 0)
  {
    return 0;
  }

  uint16_t to_end = (uint16_t)(IO_UART1_TX_RING_SIZE - s_uart1_tx_tail);
  return (s_uart1_tx_count < to_end) ? s_uart1_tx_count : to_end;
}

static void io_Uart1Tx_KickDmaLocked(void)
{
  if (s_uart1_tx_dma_active)
  {
    /* ponytail: 不在临界区内调用 io_Uart1Recover()。
       TX DMA 卡死由 io_Uart1CheckTxStuck()（周期性任务上下文，中断开启）统一检测恢复。
       若在此处关中断状态下调用 HAL_UART_Abort → HAL_DMA_Abort，其内部 HAL_GetTick()
       超时轮询会因 SysTick 停摆而变为死循环，导致 CPU 永久冻结。 */
    return;
  }
  if (s_uart1_tx_count == 0)
  {
    return;
  }

  uint16_t contig = io_Uart1Tx_ContigLenLocked();
  if (contig == 0)
  {
    return;
  }

  s_uart1_tx_dma_active = true;
  s_uart1_tx_dma_len = contig;
  s_uart1_tx_dma_start_tick = HAL_GetTick();  // 记录启动时刻，供看门狗检测

  HAL_StatusTypeDef st = HAL_UART_Transmit_DMA(io_Uart1Handle(), (uint8_t *)&s_uart1_tx_ring[s_uart1_tx_tail], contig);
  if (st != HAL_OK)
  {
    s_uart1_tx_dma_active = false;
    s_uart1_tx_dma_len = 0;
    io_MonitorBlink();
  }
}

static void io_MonitorBlink(void)
{
  static uint32_t last_blink_tick = 0;
  uint32_t now = HAL_GetTick();
  if ((now - last_blink_tick) < 200U)
  {
    return;
  }
  last_blink_tick = now;
  triggerDiagPulse(3);
}

static void io_PositiveMonitorBlink(void)
{
  static uint32_t last_blink_tick = 0;
  uint32_t now = HAL_GetTick();
  if ((now - last_blink_tick) < 80U)
  {
    return;
  }
  last_blink_tick = now;
  triggerDiagPulse(1);
}

static void MX_USART1_UART_Init(void);
/**
  * @brief  接收状态检查（与 IO_HasNewData 共用环形缓冲区逻辑）
  * @note   原 rx_data_ready 标志从未被置位，现已改为直接查询 DMA 环形缓冲区。
  *         两套 API（IO_Receive_Data / IO_HasNewData）行为一致，仅返回风格不同。
  */
bool IO_Receive_Data(void)
{
    return IO_HasNewData();
}

/**
  * @brief  串口初始化
  */
static void MX_USART1_UART_Init(void)
{
  memset(&s_io_uart1, 0, sizeof(s_io_uart1));
  s_io_uart1.pin_tx = PA_9;
  s_io_uart1.pin_rx = PA_10;
  s_io_uart1.pin_rts = NC;
  s_io_uart1.pin_cts = NC;
  s_io_uart1.rx_callback = io_Uart1RxCallback;
  s_io_uart1.tx_callback = io_Uart1TxCallback;

  // 由框架 wrapper 完成 GPIO/时钟/UART 基础初始化，并注册到内部 uart_handlers[] 供中断与回调使用
  if (!uart_init(&s_io_uart1, 115200, UART_WORDLENGTH_8B, UART_PARITY_NONE, UART_STOPBITS_1, false, false, false))
  {
    io_ErrorHandler();
  }

  // DMA 发送完成后 HAL 会开启 USART TC 中断收尾，确保 USART1_IRQn 已启用
  HAL_NVIC_SetPriority(USART1_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(USART1_IRQn);

    // DMA 时钟使能
    __HAL_RCC_DMA2_CLK_ENABLE(); 
    
    // RX DMA 配置
    hdma_usart1_rx.Instance = DMA2_Stream2; 
    hdma_usart1_rx.Init.Channel = DMA_CHANNEL_4;
    hdma_usart1_rx.Init.Direction = DMA_PERIPH_TO_MEMORY;
    hdma_usart1_rx.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_usart1_rx.Init.MemInc = DMA_MINC_ENABLE; // 【修改】开启内存地址递增，配合数组使用
    hdma_usart1_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart1_rx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    hdma_usart1_rx.Init.Mode = DMA_CIRCULAR; 
    hdma_usart1_rx.Init.Priority = DMA_PRIORITY_HIGH;
    hdma_usart1_rx.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    
    if (HAL_DMA_Init(&hdma_usart1_rx) != HAL_OK) io_ErrorHandler();
    __HAL_LINKDMA(io_Uart1Handle(), hdmarx, hdma_usart1_rx);

    // TX DMA 配置
    hdma_usart1_tx.Instance = DMA2_Stream7; 
    hdma_usart1_tx.Init.Channel = DMA_CHANNEL_4;
    hdma_usart1_tx.Init.Direction = DMA_MEMORY_TO_PERIPH;
    hdma_usart1_tx.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_usart1_tx.Init.MemInc = DMA_MINC_ENABLE; // 异步整帧发送需要内存地址递增
    hdma_usart1_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart1_tx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    hdma_usart1_tx.Init.Mode = DMA_NORMAL; 
    hdma_usart1_tx.Init.Priority = DMA_PRIORITY_MEDIUM;
    hdma_usart1_tx.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    
    if (HAL_DMA_Init(&hdma_usart1_tx) != HAL_OK) io_ErrorHandler();
    __HAL_LINKDMA(io_Uart1Handle(), hdmatx, hdma_usart1_tx);

    // 中断配置
    // RX 采用环形 DMA + 指针轮询，不启用 DMA2_Stream2 中断，避免中断风暴占满 CPU
    HAL_NVIC_DisableIRQ(DMA2_Stream2_IRQn);
    HAL_NVIC_SetPriority(DMA2_Stream7_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(DMA2_Stream7_IRQn);

    // 启动 DMA 循环接收，长度设为缓冲区大小
    HAL_UART_Receive_DMA(io_Uart1Handle(), (uint8_t *)Uart_RxBuffer, UART_RX_BUF_SIZE);

    // 本项目按环形缓冲区指针轮询读数据，不需要 RX DMA 中断
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_TC);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_TE);
}

/**
  * @brief  发送数据函数（阻塞重试，最多 retry_max 次）
  * @note   环形缓冲区满时等待 1ms 让 DMA 消费后再试，而非一击不中即失败。
  *         若所有重试耗尽仍失败，触发错误闪烁并返回 false。
  */
bool IO_Transmit_Data(uint8_t retry_max)
{
  uint8_t byte = (uint8_t)Uart_TxData;
  for (uint8_t retry = 0; retry <= retry_max; retry++)
  {
    IO_Status_t st = IO_Transmit_Async(&byte, 1);
    if (st == IO_STATUS_OK)
    {
      io_PositiveMonitorBlink();
      return true;
    }
    /* 环形缓冲区满：短暂等待 DMA 消费后释放空间 */
    HAL_Delay(1);
  }
  io_MonitorBlink();
  return false;
}

IO_Status_t IO_Transmit_Async(const uint8_t *data, uint16_t len)
{
  if ((data == NULL) || (len == 0))
  {
    return IO_STATUS_ERROR;
  }

  uint32_t primask = io_IrqLock();

  if (len > (uint16_t)(IO_UART1_TX_RING_SIZE - s_uart1_tx_count))
  {
    io_IrqUnlock(primask);
    return IO_STATUS_ERROR;
  }

  for (uint16_t i = 0; i < len; i++)
  {
    s_uart1_tx_ring[s_uart1_tx_head] = data[i];
    s_uart1_tx_head++;
    if (s_uart1_tx_head >= IO_UART1_TX_RING_SIZE)
    {
      s_uart1_tx_head = 0;
    }
  }
  s_uart1_tx_count = (uint16_t)(s_uart1_tx_count + len);

  io_Uart1Tx_KickDmaLocked();
  io_IrqUnlock(primask);
  return IO_STATUS_OK;
}

/**
  * @brief  检查是否有新数据 (环形缓冲区逻辑)
  */
bool IO_HasNewData(void)
{
    /* 挂入链路监控：每次轮询时检查 UART 错误 + TX DMA 卡死 */
    io_Uart1CheckErrors();
    io_Uart1CheckTxStuck();

    // 计算当前写指针位置 
    uint16_t rx_write_ptr = UART_RX_BUF_SIZE - __HAL_DMA_GET_COUNTER(&hdma_usart1_rx);
    
    // 如果写指针不等于读指针，说明有新数据
    return (rx_read_ptr != rx_write_ptr);
}

/**
  * @brief  获取一个接收到的字节
  */
uint8_t IO_GetRxData(void)
{
    uint8_t data = 0;
    
    // 再次计算当前写指针
    uint16_t rx_write_ptr = UART_RX_BUF_SIZE - __HAL_DMA_GET_COUNTER(&hdma_usart1_rx);
    
    if (rx_read_ptr != rx_write_ptr)
    {
        data = Uart_RxBuffer[rx_read_ptr]; // 读取数据
        rx_read_ptr++; // 移动读指针
        
        // 指针回卷
        if (rx_read_ptr >= UART_RX_BUF_SIZE)
        {
            rx_read_ptr = 0;
        }
    }
    return data;
}

/**
  * @brief  错误处理函数
  */
static void io_ErrorHandler(void)
{
    System_Error_Flag = 1;
    static uint32_t last_time = 0;
    static bool flag = false;
    static uint32_t entry_time = 0;
    
    if (entry_time == 0) {
        entry_time = HAL_GetTick();
    }
    
    while (1)
    {
        uint32_t current_time = HAL_GetTick();
        
        if (current_time - last_time > 100)
        {
            last_time = current_time;
            flag = !flag;
        }
        
        if (current_time - entry_time > 5000) 
        {
            HAL_NVIC_SystemReset();
        }
    }
}

void IO_SetTxData(uint8_t data) { Uart_TxData = data; }

/**
  * @brief  清空 RX 环形缓冲区
  * @note   先中止 DMA 接收 → 清零缓冲区 → 重启 DMA，消除 CPU/DMA 并行写同一内存的数据竞争。
  */
void IO_FlushRxDmaBuffer(void)
{
    /* 1. 停止 DMA 循环接收，消除数据竞争 */
    (void)HAL_UART_AbortReceive(io_Uart1Handle());

    /* 2. 安全清零（此时 DMA 已停止，无竞争） */
    memset((void *)Uart_RxBuffer, 0, UART_RX_BUF_SIZE);
    rx_read_ptr = 0;

    /* 3. 重新启动 DMA 循环接收 */
    HAL_UART_Receive_DMA(io_Uart1Handle(), (uint8_t *)Uart_RxBuffer, UART_RX_BUF_SIZE);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_TC);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_TE);

    rx_data_ready = false;
    s_uart1_error_count = 0;  // 主动 flush 视为恢复，清除错误计数
}

void IO_FlushTxDmaBuffer(void)
{
  (void)HAL_UART_AbortTransmit(io_Uart1Handle());

  uint32_t primask = io_IrqLock();
  s_uart1_tx_head = 0;
  s_uart1_tx_tail = 0;
  s_uart1_tx_count = 0;
  s_uart1_tx_dma_len = 0;
  s_uart1_tx_dma_active = false;
  io_IrqUnlock(primask);

  Uart_TxData = 0;
}

/**
  * @brief  DMA 接收中断服务函数
    * @note   统一交由 HAL 处理，确保完整清除中断标志并维护状态机
  */
void DMA2_Stream2_IRQHandler(void)
{
    // RX DMA 中断已关闭，保留空处理仅用于兼容链接
}

/**
  * @brief  DMA 发送中断服务函数
  * @note   调用 HAL 处理函数以更新 UART 状态机 (gState)
  */
void DMA2_Stream7_IRQHandler(void)
{
    // 这里必须调用 HAL 库函数，以便它能更新 huart1.gState 为 READY
    // 从而让 IO_Transmit_Data 中的轮询逻辑生效
    HAL_DMA_IRQHandler(&hdma_usart1_tx);
}

  static void io_Uart1RxCallback(serial_t *obj)
  {
    (void)obj;
  }

  static int io_Uart1TxCallback(serial_t *obj)
  {
    if (obj != &s_io_uart1)
    {
      return 0;
    }

    uint32_t primask = io_IrqLock();

    if (s_uart1_tx_dma_active)
    {
      uint16_t sent = s_uart1_tx_dma_len;
      s_uart1_tx_tail = (uint16_t)(s_uart1_tx_tail + sent);
      if (s_uart1_tx_tail >= IO_UART1_TX_RING_SIZE)
      {
        s_uart1_tx_tail = (uint16_t)(s_uart1_tx_tail - IO_UART1_TX_RING_SIZE);
      }

      if (s_uart1_tx_count >= sent)
      {
        s_uart1_tx_count = (uint16_t)(s_uart1_tx_count - sent);
      }
      else
      {
        s_uart1_tx_count = 0;
      }
    }

    s_uart1_tx_dma_len = 0;
    s_uart1_tx_dma_active = false;
    s_uart1_tx_dma_start_tick = 0;  // 清除看门狗计时
    s_uart1_error_count = 0;         // TX 成功即清除错误计数

    io_Uart1Tx_KickDmaLocked();
    io_IrqUnlock(primask);
    return 0;
  }

/**
  * @brief  轮询 UART 硬件错误标志，超阈值时自动恢复
  * @note   在 io_ReadByte 每次调用时执行，利用既有的 5ms 轮询周期。
  *         不依赖 HAL_UART_ErrorCallback（框架已占用该符号）。
  */
static void io_Uart1CheckErrors(void)
{
    UART_HandleTypeDef *huart = io_Uart1Handle();
    uint32_t sr = READ_REG(huart->Instance->SR);

    /* 检查 overrun / framing / noise / parity 错误 */
    if (sr & (UART_FLAG_ORE | UART_FLAG_FE | UART_FLAG_NE | UART_FLAG_PE))
    {
        s_uart1_error_count++;

        /* 清除硬件错误标志 */
        __HAL_UART_CLEAR_FLAG(huart,
            UART_FLAG_ORE | UART_FLAG_FE | UART_FLAG_NE | UART_FLAG_PE);

        /* 读取 DR 清除 ORE 锁死（STM32 手册要求） */
        if (sr & UART_FLAG_ORE)
        {
            (void)READ_REG(huart->Instance->DR);
        }

        if (s_uart1_error_count >= IO_UART1_MAX_ERROR_COUNT)
        {
            io_Uart1Recover();
        }
        else
        {
            io_MonitorBlink();
        }
    }
}

/**
  * @brief  检查 TX DMA 是否卡死（可被外部周期性调用）
  * @retval true: TX 链路正常; false: TX DMA 已卡死并触发恢复
  */
static bool io_Uart1CheckTxStuck(void)
{
    if (!s_uart1_tx_dma_active) return true;  // 无活动传输
    if (s_uart1_tx_dma_start_tick == 0) return true;

    uint32_t elapsed = HAL_GetTick() - s_uart1_tx_dma_start_tick;
    if (elapsed < IO_UART1_TX_DMA_TIMEOUT_MS) return true;

    /* TX DMA 卡死：TC 中断可能丢失，强制恢复 */
    s_uart1_error_count++;
    io_Uart1Recover();
    return false;
}

/* ---- 恢复冷却 ---- */
#define IO_UART1_RECOVER_COOLDOWN_MS  500U   // 两次恢复之间最小间隔，防止噪声风暴导致高频 abort/reinit
static uint32_t s_uart1_last_recover_tick = 0;
static bool     s_uart1_recover_in_progress = false;  // 简易重入保护

/**
  * @brief  强制恢复 UART1 外设（重建接收 DMA + 复位发送状态机）
  * @note   当 overrun 风暴或 TX DMA 卡死时调用，完整重置外设状态。
  *         外部可通过定期调用 io_Uart1CheckTxStuck() 或 HAL_UART_ErrorCallback 触发。
  *         内置冷却期 + 简易重入保护，防止反复快速恢复损坏 HAL 内部状态。
  */
static void io_Uart1Recover(void)
{
    /* 简易重入保护：正在恢复中则跳过 */
    if (s_uart1_recover_in_progress) return;
    s_uart1_recover_in_progress = true;

    /* 冷却检查：距离上次恢复不足冷却期则跳过 */
    uint32_t now = HAL_GetTick();
    if (now - s_uart1_last_recover_tick < IO_UART1_RECOVER_COOLDOWN_MS) {
        s_uart1_recover_in_progress = false;
        return;
    }
    s_uart1_last_recover_tick = now;

    /* 1. 同时中止收发 */
    HAL_UART_Abort(io_Uart1Handle());

    /* 2. 复位 TX 环形缓冲区状态（加锁） */
    uint32_t primask = io_IrqLock();
    s_uart1_tx_head = 0;
    s_uart1_tx_tail = 0;
    s_uart1_tx_count = 0;
    s_uart1_tx_dma_len = 0;
    s_uart1_tx_dma_active = false;
    s_uart1_tx_dma_start_tick = 0;
    io_IrqUnlock(primask);

    /* 3. 复位 RX 缓冲区指针 */
    rx_read_ptr = 0;
    memset((void *)Uart_RxBuffer, 0, UART_RX_BUF_SIZE);

    /* 4. 重启 DMA 循环接收 */
    HAL_UART_Receive_DMA(io_Uart1Handle(), (uint8_t *)Uart_RxBuffer, UART_RX_BUF_SIZE);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_TC);
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_TE);

    /* 5. 清除硬件错误标志 */
    __HAL_UART_CLEAR_FLAG(io_Uart1Handle(),
        UART_FLAG_ORE | UART_FLAG_FE | UART_FLAG_NE | UART_FLAG_PE);

    /* 6. 复位错误计数 */
    s_uart1_error_count = 0;

    s_uart1_recover_in_progress = false;
    io_MonitorBlink();
}

void IO_Init(void)
{
    MX_USART1_UART_Init();
}
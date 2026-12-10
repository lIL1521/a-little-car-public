#include "swo.h"
#include "FreeRTOS.h"
#include "semphr.h"

#ifdef ENABLE_SWO_LOG

/*

 * 本框架 (framework-arduinoststm32 / CMSIS) 的 STM32F4 设备头

 * 未定义 TPIU (TPI)，core_cm4.h 也没有 TPIU_Type（只在 core_cm23.h 里有）。

 * 这里按 ARM TPIU 寄存器布局自行声明，基址 0xE0040000。

 */

#ifndef TPI

struct TPIU_TypeDef
{
    volatile uint32_t SSPSR; /* 0x000 */
    volatile uint32_t CSPSR; /* 0x004 */
    uint32_t _r0[2];         /* 0x008 */
    volatile uint32_t ACPR;  /* 0x010 */
    uint32_t _r1;            /* 0x014 */
    uint32_t _r2[54];        /* 0x018 .. 0x0EC */
    volatile uint32_t SPPR;  /* 0x0F0 */
    uint32_t _r3;            /* 0x0F4 */
    uint32_t _r4[130];       /* 0x0F8 .. 0x2FC */
    volatile uint32_t FFSR;  /* 0x300 */
    volatile uint32_t FFCR;  /* 0x304 */
};

#define TPI (reinterpret_cast<TPIU_TypeDef *>(0xE0040000UL))

#endif /* TPI */

SWOClass SWO;

/*

 * STM32F407:

 *

 * SWDIO  -> PA13

 * SWCLK  -> PA14

 * SWO    -> PB3 / TRACESWO

 *

 * ITM Stimulus Port 0

 * TPIU output: NRZ/UART

 */

void SWOClass::begin(uint32_t baud)

{

    _baud = baud;

    /*

     * 开启 Trace 功能

     */

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;

    /*

     * 解锁 ITM

     */

    ITM->LAR = 0xC5ACCE55;

    /*

     * 先关闭 ITM

     */

    ITM->TCR = 0;

    ITM->TER = 0;

    /*

     * 配置 PB3 = TRACESWO

     *

     * STM32F407:

     * PB3 = JTDO / TRACESWO

     * Alternate Function 0

     */

    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;

    /*

     * MODER:

     * 00 = Input

     * 01 = Output

     * 10 = Alternate Function

     * 11 = Analog

     */

    GPIOB->MODER &= ~(3UL << (3 * 2));

    GPIOB->MODER |=  (2UL << (3 * 2));

    /*

     * PB3 AF0 = SWO

     */

    GPIOB->AFR[0] &= ~(0xFUL << (3 * 4));

    GPIOB->AFR[0] |=  (0x0UL << (3 * 4));

    /*

     * 高速输出

     */

    GPIOB->OSPEEDR &= ~(3UL << (3 * 2));

    GPIOB->OSPEEDR |=  (3UL << (3 * 2));

    /*

     * 无上下拉

     */

    GPIOB->PUPDR &= ~(3UL << (3 * 2));

    /*

     * TPIU:

     *

     * SPPR = 2

     * NRZ / UART asynchronous mode

     */

    TPI->SPPR = 2;

    /*

     * SWO baud rate

     *

     * baud = SystemCoreClock / (ACPR + 1)

     *

     * 例如：

     * SystemCoreClock = 168 MHz

     * baud = 2 MHz

     *

     * ACPR = 168000000 / 2000000 - 1

     *      = 83

     */

    if (baud == 0)

    {

        baud = 2000000;

    }

    uint32_t prescaler = (SystemCoreClock / baud);

    if (prescaler == 0)

    {

        prescaler = 1;

    }

    TPI->ACPR = prescaler - 1;

    /*

     * Trace formatter

     */

    TPI->FFCR = 0x00000100;

    /*

     * 开启 ITM Port 0

     */

    ITM->TER = 1UL << 0;

    /*

     * 开启 ITM

     *

     * ITMENA = 1

     * TSENA  = 1

     */

    ITM->TCR =

        ITM_TCR_ITMENA_Msk |

        ITM_TCR_TSENA_Msk;

}

/*

 * 判断调试器是否连接，以及 ITM Port 0 是否可以发送

 */

bool SWOClass::available() const

{

    return

        (CoreDebug->DEMCR & CoreDebug_DEMCR_TRCENA_Msk) &&

        (ITM->TCR & ITM_TCR_ITMENA_Msk) &&

        (ITM->TER & (1UL << 0));

}

/*

 * 输出一个字符

 *

 * 非阻塞设计：

 *

 * 如果当前没有 debugger / SWO trace，

 * 直接丢弃，不让应用程序卡死。

 */

size_t SWOClass::write(uint8_t c)
{
    if ((ITM->TCR & ITM_TCR_ITMENA_Msk) == 0) return 1;
    if ((ITM->TER & (1u << 0)) == 0)          return 1;

    /* ponytail: 不丢日志 → FIFO 满时等排空。1 Mbit/s ≈ 10µs/字节，
       预算给 5 倍余量（~50µs @168MHz）。只有持续超过 ~20 KB/s 才会丢；
       若 TPIU 根本没抽水（无调试器+trace 未开），单字节代价也被限制在 50µs。 */
    for (uint32_t spin = 0; ITM->PORT[0].u32 == 0; ++spin)
    {
        if (spin >= 1000UL)   /* ≈50µs @168MHz */
        {
            return 1;
        }
    }

    ITM->PORT[0].u8 = c;
    return 1;
}

size_t SWOClass::write(const uint8_t *buffer, size_t size)

{

    if (buffer == nullptr)

    {

        return 0;

    }

    for (size_t i = 0; i < size; ++i)

    {

        write(buffer[i]);

    }

    return size;

}

#else

SWOClass SWO;

#endif

LogClass Log;

/* ponytail: 递归互斥 —— write(const char*) 会再进 write(buf,size)；
   在 begin() 首次调用时创建。 */
static SemaphoreHandle_t s_log_mutex = nullptr;

void LogClass::lock()
{
    /* 中断上下文不取锁（也不解锁）：避免 ISR 里阻塞/断言失败 */
    if (s_log_mutex == nullptr || __get_IPSR() != 0U)
    {
        return;
    }
    (void)xSemaphoreTakeRecursive(s_log_mutex, portMAX_DELAY);
}

void LogClass::unlock()
{
    if (s_log_mutex == nullptr || __get_IPSR() != 0U)
    {
        return;
    }
    (void)xSemaphoreGiveRecursive(s_log_mutex);
}

/*

 * ============================================================

 * begin

 * ============================================================

 */

void LogClass::begin(uint32_t swoBaud)

{

    if (s_log_mutex == nullptr)
    {
        s_log_mutex = xSemaphoreCreateRecursiveMutex();
    }

#ifdef ENABLE_SWO_LOG

    SWO.begin(swoBaud);

#endif

}

/*

 * ============================================================

 * write(uint8_t)

 * ============================================================

 */

size_t LogClass::write(uint8_t c)

{

    lock();

#ifdef ENABLE_USB_LOG

    Serial.write(c);

#endif

#ifdef ENABLE_SWO_LOG

    SWO.write(c);

#endif

    unlock();

    return 1;

}

/*

 * ============================================================

 * write(buffer, size)

 * ============================================================

 */

size_t LogClass::write(const uint8_t *buffer, size_t size)

{

    if (buffer == nullptr)

    {

        return 0;

    }

    lock();

#ifdef ENABLE_USB_LOG

    Serial.write(buffer, size);

#endif

#ifdef ENABLE_SWO_LOG

    SWO.write(buffer, size);

#endif

    unlock();

    return size;

}

/*

 * ============================================================

 * write(const char *)

 * ============================================================

 */

size_t LogClass::write(const char *str)

{

    if (str == nullptr)

    {

        return 0;

    }

    return write(

        reinterpret_cast<const uint8_t *>(str),

        strlen(str)

    );

}

/*

 * ============================================================

 * printf

 * ============================================================

 */

void LogClass::printf(const char *format, ...)

{

    if (format == nullptr)

    {

        return;

    }

    va_list args;

    va_start(args, format);

    vprintf(format, args);

    va_end(args);

}

/*

 * ============================================================

 * vprintf

 * ============================================================

 */

void LogClass::vprintf(const char *format, va_list args)

{

    if (format == nullptr)

    {

        return;

    }

    /*

     * 日志缓存大小

     *

     * 一般日志足够。

     *

     * 如果你的 printf 单条日志可能超过 512 字节，

     * 可以改成 1024。

     */

    constexpr size_t LOG_BUFFER_SIZE = 512;

    char buffer[LOG_BUFFER_SIZE];

    /*

     * vsnprintf 会自动保证字符串结尾 '\0'

     */

    int length = vsnprintf(

        buffer,

        sizeof(buffer),

        format,

        args

    );

    if (length <= 0)

    {

        return;

    }

    /*

     * 实际输出长度不能超过 buffer

     */

    size_t outputLength =

        static_cast<size_t>(length);

    if (outputLength >= sizeof(buffer))

    {

        outputLength = sizeof(buffer) - 1;

    }

    write(

        reinterpret_cast<const uint8_t *>(buffer),

        outputLength

    );

}

/*

 * ============================================================

 * C 桥接

 *

 * .c 文件无法包含 swo.h（内含 C++ 类），需要日志时自行声明并调用本函数。

 * 输出通道与 LOG_PRINTF 一致，受 ENABLE_USB_LOG / ENABLE_SWO_LOG 控制。

 * ============================================================

 */

extern "C" void log_printf(const char *format, ...)

{

    if (format == nullptr)

    {

        return;

    }

    va_list args;

    va_start(args, format);

    Log.vprintf(format, args);

    va_end(args);

}
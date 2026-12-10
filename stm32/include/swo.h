#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#define ENABLE_USB_LOG 0
#define ENABLE_SWO_LOG 1

/* ponytail: 下方全部用 #ifdef 判断，宏即使为 0 也算"已定义"；
   这里把 0 真正 undef，让 0 起到关闭作用。天花板：若要改用 -D 传入，
   需先删掉本块并把这些 #ifdef 全部换成 #if。 */
#if !ENABLE_USB_LOG
#undef ENABLE_USB_LOG
#endif
#if !ENABLE_SWO_LOG
#undef ENABLE_SWO_LOG
#endif

#ifdef ENABLE_SWO_LOG

class SWOClass : public Print
{
public:
    void begin(uint32_t baud = 2000000);

    virtual size_t write(uint8_t c) override;
    virtual size_t write(const uint8_t *buffer, size_t size) override;

    bool available() const;

private:
    uint32_t _baud = 2000000;
};

extern SWOClass SWO;

#else

class SWOClass : public Print
{
public:
    void begin(uint32_t = 2000000) {}

    virtual size_t write(uint8_t) override
    {
        return 1;
    }

    virtual size_t write(const uint8_t *, size_t size) override
    {
        return size;
    }

    bool available() const
    {
        return false;
    }
};

extern SWOClass SWO;

#endif


/*
 * ============================================================
 * 日志配置
 * ============================================================
 *
 * ENABLE_USB_LOG
 *     输出到 Arduino USB CDC Serial
 *
 * ENABLE_SWO_LOG
 *     输出到 SWO / ITM Port 0
 *
 *
 * 两者可以独立打开。
 */


/*
 * ============================================================
 * LogClass
 * ============================================================
 */

class LogClass
{
public:

    /*
     * 初始化日志系统
     */
    void begin(uint32_t swoBaud = 2000000);


    /*
     * 行级互斥：包住一整条日志，避免多任务交叉输出。
     * 递归锁（write(const char*) 内部还会再取一次）；
     * 中断上下文自动旁路，不会死锁。
     */
    void lock();
    void unlock();


    /*
     * 基本 print
     */
    template <typename T>
    void print(const T &value)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.print(value);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.print(value);
#endif
        unlock();
    }


    /*
     * print + 换行
     */
    template <typename T>
    void println(const T &value)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.println(value);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.println(value);
#endif
        unlock();
    }


    /*
     * 空 println()
     */
    void println()
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.println();
#endif

#ifdef ENABLE_SWO_LOG
        SWO.println();
#endif
        unlock();
    }


    /*
     * char
     */
    void print(char c)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.print(c);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.print(c);
#endif
        unlock();
    }


    /*
     * C string
     */
    void print(const char *str)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.print(str);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.print(str);
#endif
        unlock();
    }


    void println(const char *str)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.println(str);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.println(str);
#endif
        unlock();
    }


    /*
     * 字符串
     */
    void print(const String &str)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.print(str);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.print(str);
#endif
        unlock();
    }


    void println(const String &str)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.println(str);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.println(str);
#endif
        unlock();
    }


    /*
     * 指定进制
     */
    template <typename T>
    void print(const T &value, int format)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.print(value, format);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.print(value, format);
#endif
        unlock();
    }


    template <typename T>
    void println(const T &value, int format)
    {
        lock();
#ifdef ENABLE_USB_LOG
        Serial.println(value, format);
#endif

#ifdef ENABLE_SWO_LOG
        SWO.println(value, format);
#endif
        unlock();
    }


    /*
     * 原始字节输出
     */
    size_t write(uint8_t c);

    size_t write(const uint8_t *buffer, size_t size);

    size_t write(const char *str);


    /*
     * printf
     */
    void printf(const char *format, ...);


    /*
     * vprintf
     */
    void vprintf(const char *format, va_list args);
};


extern LogClass Log;


/*
 * ============================================================
 * 统一日志宏
 * ============================================================
 */

#define LOG_BEGIN(...)       Log.begin(__VA_ARGS__)

#define LOG_PRINT(...)       Log.print(__VA_ARGS__)
#define LOG_PRINTLN(...)     Log.println(__VA_ARGS__)

#define LOG_WRITE(...)       Log.write(__VA_ARGS__)

#define LOG_PRINTF(...)      Log.printf(__VA_ARGS__)
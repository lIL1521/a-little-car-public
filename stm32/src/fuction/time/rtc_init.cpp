#include "timesync.h"
#include "swo.h"
#include "stm32f4xx_hal.h"
#include <stdio.h>
#include <Arduino.h>

/* ── RTC handle ──────────────────────────────────────────────────────── */
static RTC_HandleTypeDef s_hrtc;

/* ── Backup register sentinel ─────────────────────────────────────────── */
#define RTC_BKP_SENTINEL 0x52544300UL /* "RTC\0" */
#define RTC_BKP_SENTINEL_REG RTC_BKP_DR0
#define RTC_BKP_TIMESTAMP_REG RTC_BKP_DR1

/* ── Local (static) epoch helpers ─────────────────────────────────────── */
static bool is_leap(int year)
{
    return ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
}

/**
 * @brief  Unix timestamp → calendar fields (UTC)
 */
static void unix_to_cal(uint32_t ts,
                        int *year, int *month, int *day,
                        int *hour, int *minute, int *second)
{
    static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    *hour = (int)((ts % 86400U) / 3600U);
    *minute = (int)((ts % 3600U) / 60U);
    *second = (int)(ts % 60U);

    uint32_t days = ts / 86400U;
    int y = 1970;
    while (1)
    {
        uint32_t dy = is_leap(y) ? 366U : 365U;
        if (days < dy)
            break;
        days -= dy;
        y++;
    }
    *year = y;

    int m = 0;
    while (m < 12)
    {
        uint32_t dm = (uint32_t)dim[m];
        if (m == 1 && is_leap(y))
            dm = 29U;
        if (days < dm)
            break;
        days -= dm;
        m++;
    }
    *month = m + 1;
    *day = (int)days + 1;
}

/**
 * @brief  Calendar fields → Unix timestamp (UTC)
 */
static uint32_t cal_to_unix(int year, int month, int day,
                            int hour, int minute, int second)
{
    static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    uint32_t days = 0;
    for (int y = 1970; y < year; y++)
    {
        days += is_leap(y) ? 366U : 365U;
    }
    for (int m = 1; m < month; m++)
    {
        days += (uint32_t)dim[m - 1];
        if (m == 2 && is_leap(year))
            days++;
    }
    days += (uint32_t)(day - 1);

    return days * 86400U + (uint32_t)(hour * 3600U + minute * 60U + second);
}

/* ═══════════════════════════════════════════════════════════════════════
 *  公共 API
 * ═══════════════════════════════════════════════════════════════════════ */

/**
 * @brief  初始化 STM32 RTC，时钟源 LSE (32.768 kHz)
 * @note   首次上电 / VBAT 掉电后，RTC 日历被复位，需外部对时
 *         若备份域保持供电，RTC 继续走时，本函数做轻量恢复；
 *         若 RTC 时钟不跑（备份域残留脏配置），自动复位备份域重试。
 */
void MX_RTC_Init(void)
{
    /* ── 1. 使能电源时钟 + 备份域访问 ──────────────────────────── */
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();

    /* ── 2. 配置 LSE（使用 HAL 标准 API） ──────────────────────── */
    RCC_OscInitTypeDef osc = {0};
    osc.OscillatorType = RCC_OSCILLATORTYPE_LSE;
    osc.LSEState = RCC_LSE_ON;

    bool lse_ok = false;
    if (HAL_RCC_OscConfig(&osc) == HAL_OK)
    {
        /* 等待 LSE 稳定（最长 5 s） */
        uint32_t tick = HAL_GetTick();
        while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY) == 0U)
        {
            if ((HAL_GetTick() - tick) > 5000U)
            {
                Log.println("RTC: LSE start timeout → fallback to LSI");
                goto use_lsi;
            }
        }
        lse_ok = true;
    }
    else
    {
        Log.println("RTC: HAL_RCC_OscConfig(LSE) failed → fallback to LSI");
    }

use_lsi:
    if (!lse_ok)
    {
        __HAL_RCC_LSE_CONFIG(RCC_LSE_OFF);
        __HAL_RCC_LSI_ENABLE();
        uint32_t tick = HAL_GetTick();
        while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY) == 0U)
        {
            if ((HAL_GetTick() - tick) > 2000U)
            {
                Log.println("RTC: LSI start timeout — ABORT");
                return;
            }
        }
    }

    /* ── 3. 用 HAL 标准 API 选择 RTC 时钟源 ────────────────────── */
    RCC_PeriphCLKInitTypeDef pclk = {0};
    pclk.PeriphClockSelection = RCC_PERIPHCLK_RTC;
    pclk.RTCClockSelection = lse_ok ? RCC_RTCCLKSOURCE_LSE
                                    : RCC_RTCCLKSOURCE_LSI;
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK)
    {
        Log.println("RTC: PeriphCLKConfig failed");
        return;
    }

    /* ── 4. 使能 RTC 时钟 ──────────────────────────────────────── */
    __HAL_RCC_RTC_ENABLE();

    /* ── 5. RTC 句柄配置 + 初始化 ──────────────────────────────── */
    s_hrtc.Instance = RTC;
    s_hrtc.Init.HourFormat = RTC_HOURFORMAT_24;
    s_hrtc.Init.AsynchPrediv = 127; /* LSE: 32768/(128·256)=1 Hz; LSI ≈32 kHz 也能用 */
    s_hrtc.Init.SynchPrediv = 255;
    s_hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
    s_hrtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
    s_hrtc.Init.OutPutType = RTC_OUTPUT_TYPE_OPENDRAIN;

    HAL_StatusTypeDef rc;
    bool clock_ok = false;

    for (int attempt = 0; attempt < 2; attempt++)
    {
        rc = HAL_RTC_Init(&s_hrtc);
        if (rc != HAL_OK)
        {
            Log.print("RTC: HAL_RTC_Init failed (");
            Log.print(rc);
            Log.println(")");
            return;
        }

        /* INITS 只在 SetDate 写入非零年份后才置位，此处仅记录 */
        if (__HAL_RTC_IS_CALENDAR_INITIALIZED(&s_hrtc) == 0U)
        {
            Log.println("RTC: INITS=0 (calendar year not set yet — normal before first SetDate)");
        }

        /* 验证 RTC 是否真的在走：读两次秒数，跨 1.1 秒 */
        RTC_TimeTypeDef t1 = {0}, t2 = {0};
        RTC_DateTypeDef d_dummy = {0}; // 用于解锁的占位变量
        HAL_RTC_GetTime(&s_hrtc, &t1, RTC_FORMAT_BIN);
        HAL_RTC_GetDate(&s_hrtc, &d_dummy, RTC_FORMAT_BIN); // 必须有这一步来解锁！
        HAL_Delay(1100);
        HAL_RTC_GetTime(&s_hrtc, &t2, RTC_FORMAT_BIN);
        HAL_RTC_GetDate(&s_hrtc, &d_dummy, RTC_FORMAT_BIN); // 再次解锁

        if (t2.Seconds != t1.Seconds || t2.Minutes != t1.Minutes)
        {
            // 现在只要硬件正常，这里就能正确判断出时钟在走了
            clock_ok = true;
            break;
        }

        /* 时钟不跑：打印 BDCR 寄存器值用于硬件诊断 */
        Log.print("RTC: clock NOT ticking — BDCR=0x");
        Log.println((uint32_t)RCC->BDCR, HEX);

        /* 第一次失败：若当前是 LSE，强制切 LSI 重试；若已是 LSI 则复位备份域 */
        if (attempt == 0)
        {
            if (lse_ok)
            {
                Log.println("RTC: LSE reports ready but clock won't tick → forcing LSI");
                lse_ok = false;
                /* 关 LSE，开 LSI */
                __HAL_RCC_LSE_CONFIG(RCC_LSE_OFF);
                __HAL_RCC_LSI_ENABLE();
                uint32_t tk = HAL_GetTick();
                while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY) == 0U)
                {
                    if ((HAL_GetTick() - tk) > 2000U)
                        break;
                }
                pclk.RTCClockSelection = RCC_RTCCLKSOURCE_LSI;
                HAL_RCCEx_PeriphCLKConfig(&pclk);
                __HAL_RCC_RTC_ENABLE();
            }
            else
            {
                Log.println("RTC: LSI also not ticking — resetting backup domain...");
                HAL_RTC_DeInit(&s_hrtc);
                __HAL_RCC_BACKUPRESET_FORCE();
                __HAL_RCC_BACKUPRESET_RELEASE();
                HAL_PWR_EnableBkUpAccess();
                __HAL_RCC_LSI_ENABLE();
                uint32_t tk = HAL_GetTick();
                while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY) == 0U)
                {
                    if ((HAL_GetTick() - tk) > 2000U)
                        break;
                }
                pclk.RTCClockSelection = RCC_RTCCLKSOURCE_LSI;
                HAL_RCCEx_PeriphCLKConfig(&pclk);
                __HAL_RCC_RTC_ENABLE();
            }
        }
        else
        {
            Log.println("RTC: STILL not ticking after backup reset — giving up");
        }
    }

    if (!clock_ok)
    {
        Log.println("RTC: hardware clock unavailable, software time only");
    }
}

/**
 * @brief  从 RTC 读取当前 Unix 时间戳
 * @return Unix 时间戳（UTC 秒）；若 RTC 日历未初始化则返回 0
 */
uint32_t RTC_GetUnixTimestamp(void)
{
    if (__HAL_RTC_IS_CALENDAR_INITIALIZED(&s_hrtc) == 0U)
    {
        return 0UL;
    }

    RTC_TimeTypeDef t = {0};
    RTC_DateTypeDef d = {0};

    /* 关中断防影子寄存器读到跨秒进位中间态（RM0090 §26.3.6） */
    __disable_irq();
    HAL_RTC_GetTime(&s_hrtc, &t, RTC_FORMAT_BIN);
    HAL_RTC_GetDate(&s_hrtc, &d, RTC_FORMAT_BIN); /* 解锁影子寄存器 */
    __enable_irq();

    return cal_to_unix(2000 + (int)d.Year, (int)d.Month, (int)d.Date,
                       (int)t.Hours, (int)t.Minutes, (int)t.Seconds);
}

/**
 * @brief  将 Unix 时间戳写入 RTC 日历，同时写备份域 sentinel
 * @param  timestamp  Unix 时间戳（UTC 秒）
 */
void RTC_SetUnixTimestamp(uint32_t timestamp)
{
    int year, month, day, hour, minute, second;
    unix_to_cal(timestamp, &year, &month, &day, &hour, &minute, &second);

    RTC_TimeTypeDef t = {0};
    t.Hours = (uint8_t)hour;
    t.Minutes = (uint8_t)minute;
    t.Seconds = (uint8_t)second;
    t.TimeFormat = RTC_HOURFORMAT_24;
    t.SubSeconds = 0U;

    RTC_DateTypeDef d = {0};
    d.Year = (uint8_t)(year - 2000);
    d.Month = (uint8_t)month;
    d.Date = (uint8_t)day;
    d.WeekDay = RTC_WEEKDAY_MONDAY; /* ponytail: 占位，RTC 硬件会自动重算 */

    HAL_StatusTypeDef rc_t = HAL_RTC_SetTime(&s_hrtc, &t, RTC_FORMAT_BIN);
    HAL_StatusTypeDef rc_d = HAL_RTC_SetDate(&s_hrtc, &d, RTC_FORMAT_BIN);

    if (rc_t != HAL_OK || rc_d != HAL_OK)
    {
        Log.print("RTC: SetTime/SetDate FAILED (t=");
        Log.print(rc_t);
        Log.print(" d=");
        Log.print(rc_d);
        Log.println(")");
        return;
    }

    /* 写备份域 sentinel → 断电重启后可识别为有效时间 */
    HAL_PWR_EnableBkUpAccess();
    HAL_RTCEx_BKUPWrite(&s_hrtc, RTC_BKP_SENTINEL_REG, RTC_BKP_SENTINEL);
    HAL_RTCEx_BKUPWrite(&s_hrtc, RTC_BKP_TIMESTAMP_REG, timestamp);

    Log.print("RTC: timestamp set → ");
    Log.print(timestamp);
    Log.print(" (");
    Log.print(year);
    Log.print('-');
    Log.print(month);
    Log.print('-');
    Log.print(day);
    Log.print(' ');
    Log.print(hour);
    Log.print(':');
    Log.print(minute);
    Log.print(':');
    Log.print(second);
    Log.println(')');
}

/**
 * @brief  检查 RTC 时间是否有效（日历已初始化 + sentinel 匹配）
 * @return true: RTC 走时正常且曾被设置过；false: 需要外部对时
 */
bool RTC_IsTimeValid(void)
{
    if (__HAL_RTC_IS_CALENDAR_INITIALIZED(&s_hrtc) == 0U)
    {
        Log.println("RTC: calendar NOT initialized");
        return false;
    }

    /* 备份域读操作前需确保 DBP 已置位（系统复位后会被清除） */
    HAL_PWR_EnableBkUpAccess();
    uint32_t sentinel = HAL_RTCEx_BKUPRead(&s_hrtc, RTC_BKP_SENTINEL_REG);
    /* 恢复 BYPSHAD —— HAL_RTCEx_BKUPRead 会置位此位，
       若不清除会导致后续 RTC_ExitInitMode 跳过时钟同步检查 */
    CLEAR_BIT(s_hrtc.Instance->CR, RTC_CR_BYPSHAD);

    Log.print("RTC: BKP_DR0 sentinel = 0x");
    Log.println(sentinel, HEX);

    if (sentinel != RTC_BKP_SENTINEL)
    {
        Log.println("RTC: sentinel mismatch → time invalid");
        return false;
    }

    return true;
}

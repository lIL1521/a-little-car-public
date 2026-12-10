#include "timesync.h"
#include "swo.h"

uint32_t last_time_show_ms = 0;
static const uint32_t LOCAL_TIMEZONE_OFFSET_SECONDS = 8U * 3600U;
static TaskHandle_t s_time_show_task_handle = NULL;

#define TIME_SHOW_STACK 512
static StackType_t s_time_show_stack[TIME_SHOW_STACK];
static StaticTask_t s_time_show_tcb;

static bool is_leap_year(int year)
{
    return ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
}

static void epoch_to_datetime(uint32_t ts, int *year, int *month, int *day, int *hour, int *minute, int *second)
{
    static const int days_in_month[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    uint32_t seconds_of_day = ts % 86400U;
    uint32_t days = ts / 86400U;

    *hour = (int)(seconds_of_day / 3600U);
    seconds_of_day %= 3600U;
    *minute = (int)(seconds_of_day / 60U);
    *second = (int)(seconds_of_day % 60U);

    int y = 1970;
    while (true)
    {
        uint32_t days_in_year = is_leap_year(y) ? 366U : 365U;
        if (days < days_in_year)
        {
            break;
        }
        days -= days_in_year;
        y++;
    }

    int m = 0;
    while (m < 12)
    {
        uint32_t dim = (uint32_t)days_in_month[m];
        if ((m == 1) && is_leap_year(y))
        {
            dim = 29U;
        }
        if (days < dim)
        {
            break;
        }
        days -= dim;
        m++;
    }

    *year = y;
    *month = m + 1;
    *day = (int)days + 1;
}

static void time_show_rtc_immediate(void)
{
    uint32_t ts_utc = TimeSync_GetLocalTimestamp();
    uint32_t ts_local = ts_utc + LOCAL_TIMEZONE_OFFSET_SECONDS;
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    char buf[32] = {0};

    epoch_to_datetime(ts_local, &year, &month, &day, &hour, &minute, &second);
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d", year, month, day, hour, minute, second);

    Log.printf("REAL_TIME: %s\n", buf);   /* ponytail: 单次调用 = 整行原子，不再被其它任务插断 */
}



static void TimeShowTask(void *pvParameters)
{
    TickType_t period_ticks = (TickType_t)(uintptr_t)pvParameters;
    if (period_ticks == 0U)
    {
        period_ticks = pdMS_TO_TICKS(1000U);
    }

    TickType_t last_wake = xTaskGetTickCount();
    for (;;)
    {
        time_show_rtc_immediate();
        vTaskDelayUntil(&last_wake, period_ticks);
    }
}

void time_show_rtc(){
    if ((HAL_GetTick() - last_time_show_ms) < 1000U)
    {
        return;
    }
    last_time_show_ms = HAL_GetTick();
    time_show_rtc_immediate();
}

bool TimeSync_StartShowTask(uint32_t priority, uint16_t stack_depth, uint32_t period_ms)
{
    if (period_ms == 0U)
    {
        period_ms = 1000U;
    }

    if (s_time_show_task_handle != NULL)
    {
        return true;
    }

    s_time_show_task_handle = xTaskCreateStatic(TimeShowTask,
                                                "time_show",
                                                TIME_SHOW_STACK,
                                                (void *)(uintptr_t)pdMS_TO_TICKS(period_ms),
                                                (UBaseType_t)priority,
                                                s_time_show_stack,
                                                &s_time_show_tcb);
    return (s_time_show_task_handle != NULL);
}
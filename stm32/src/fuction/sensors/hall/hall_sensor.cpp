/*
 * 霍尔 A/B 正交输入: PD10=A, PD11=B (同一编码器)
 * - GPIO 上拉输入 + 双边沿中断, 中断内只记录时间戳/方向/计数
 * - 主循环交给纯 C 模块算周期/转速/带符号线速度
 * - 1s 输出一次日志 (HALL_SENSOR_LOG_EN=0 关闭)
 */
#include "sensors/hall_sensor.h"
#include "open_calc.h"

#if OPEN_SENSOR_HALL

#include <Arduino.h>

#include "stm32f4xx_hal.h"
#include "swo.h"

#ifndef HALL_SENSOR_LOG_EN
#define HALL_SENSOR_LOG_EN 1
#endif

#define HALL_LOG_MS     1000u

static HallSpeedState_t  s_state;
static volatile uint32_t s_prev_edge_us;
static volatile uint32_t s_last_edge_us;
static volatile int8_t   s_prev_dir;
static volatile int8_t   s_last_dir;
static volatile uint32_t s_edge_count;
static uint32_t s_seen_count;
static bool     s_ready;
static uint32_t s_last_log_ms;

/* 只保留最近两个边沿: 轮询比边沿慢时可跳过中间边沿, 周期仍取最新一段 */
static void hall_record_edge(bool a_edge)
{
    uint8_t a = (digitalRead(PD10) == HIGH) ? 1u : 0u;
    uint8_t b = (digitalRead(PD11) == HIGH) ? 1u : 0u;
    uint32_t now = micros();
    int8_t dir;

    /* 正交四倍频: A 变化时 A!=B 为正向; B 变化时 A==B 为正向 */
    if (a_edge)
        dir = (a != b) ? 1 : -1;
    else
        dir = (a == b) ? 1 : -1;

#if HALL_SENSOR_DIR_INVERT
    dir = -dir;
#endif

    s_prev_edge_us = s_last_edge_us;
    s_last_edge_us = now;
    s_prev_dir     = s_last_dir;
    s_last_dir     = dir;
    s_edge_count++;
}

static void hall_isr_a(void)
{
    hall_record_edge(true);
}

static void hall_isr_b(void)
{
    hall_record_edge(false);
}

const HallSpeedState_t *hall_sensor_state(void)
{
    return &s_state;
}

void hall_sensor_init(void)
{
    HallSpeedConfig_t cfg;

    if (s_ready)
        return;

    pinMode(PD10, INPUT_PULLUP);
    pinMode(PD11, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(PD10), hall_isr_a, CHANGE);
    attachInterrupt(digitalPinToInterrupt(PD11), hall_isr_b, CHANGE);

    cfg.pulses_per_rev        = HALL_SENSOR_PULSES_PER_REV;
    cfg.wheel_circumference_m = HALL_SENSOR_WHEEL_CIRC_M;
    cfg.max_speed_mps         = HALL_SENSOR_MAX_MPS;
    cfg.timeout_us            = 500000u;
    hall_speed_init(&s_state, &cfg);

    s_ready = true;
}

void hall_sensor_poll(void)
{
    uint32_t now;

    if (!s_ready)
        return;

    now = micros();

    if (s_edge_count != s_seen_count)
    {
        uint32_t prev_us = s_prev_edge_us;
        uint32_t last_us = s_last_edge_us;
        int8_t   prev_dir = s_prev_dir;
        int8_t   last_dir = s_last_dir;

        s_seen_count = s_edge_count;
        (void)hall_speed_on_edge(&s_state, prev_us, prev_dir);
        (void)hall_speed_on_edge(&s_state, last_us, last_dir);
    }
    (void)hall_speed_tick(&s_state, now);

#if HALL_SENSOR_LOG_EN
    if ((uint32_t)(millis() - s_last_log_ms) >= HALL_LOG_MS)
    {
        s_last_log_ms = millis();
        Log.printf("[HALL] pps=%lu rpm=%ld mm_s=%ld dir=%d edges=%lu\r\n",
                   (unsigned long)s_state.freq_hz,
                   (long)s_state.rpm,
                   (long)(s_state.speed_mps * 1000.0f),
                   (int)s_state.dir,
                   (unsigned long)s_edge_count);
    }
#endif
}

#else /* !OPEN_SENSOR_HALL */

void hall_sensor_init(void) {}
void hall_sensor_poll(void) {}
const HallSpeedState_t *hall_sensor_state(void)
{
    return NULL;
}

#endif /* OPEN_SENSOR_HALL */

/*
 * 霍尔方波测速 (纯 C)
 * - 单编码器 A/B 正交: 每个边沿注入方向, 速度带符号
 * - 边沿时间戳 -> 周期 -> 频率 -> 转速 -> 线速度
 * - 超时无脉冲: 速度归零, ready/dir 复位, 下一个边沿重新起算
 */
#include "calc/hall_speed_calc.h"
#include "calc/calc_guard.h"

#include <string.h>

#define HALL_DEFAULT_PPR        1.0f
#define HALL_DEFAULT_CIRC_M     0.204f
#define HALL_DEFAULT_MAX_MPS    1.5f
#define HALL_DEFAULT_TIMEOUT_US 500000u

static void hall_defaults(HallSpeedConfig_t *c)
{
    c->pulses_per_rev         = HALL_DEFAULT_PPR;
    c->wheel_circumference_m  = HALL_DEFAULT_CIRC_M;
    c->max_speed_mps          = HALL_DEFAULT_MAX_MPS;
    c->timeout_us             = HALL_DEFAULT_TIMEOUT_US;
}

static bool hall_config_ok(const HallSpeedConfig_t *c)
{
    return c != NULL &&
           calc_is_finite(c->pulses_per_rev) && c->pulses_per_rev > 0.0f &&
           calc_is_finite(c->wheel_circumference_m) && c->wheel_circumference_m > 0.0f;
}

void hall_speed_reset(HallSpeedState_t *s)
{
    if (s == NULL)
        return;
    s->pulse_count  = 0;
    s->last_edge_us = 0;
    s->period_us    = 0;
    s->freq_hz      = 0.0f;
    s->rpm          = 0.0f;
    s->speed_mps    = 0.0f;
    s->dir          = 0;
    s->ready        = false;
    s->valid        = false;
}

void hall_speed_init(HallSpeedState_t *s, const HallSpeedConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    if (cfg != NULL)
        s->cfg = *cfg;
    else
        hall_defaults(&s->cfg);

    /* 零/非法字段兜底为默认值 */
    {
        HallSpeedConfig_t d;
        hall_defaults(&d);

        if (!calc_is_finite(s->cfg.pulses_per_rev) || s->cfg.pulses_per_rev <= 0.0f)
            s->cfg.pulses_per_rev = d.pulses_per_rev;
        if (!calc_is_finite(s->cfg.wheel_circumference_m) ||
            s->cfg.wheel_circumference_m <= 0.0f)
            s->cfg.wheel_circumference_m = d.wheel_circumference_m;
        if (!calc_is_finite(s->cfg.max_speed_mps) || s->cfg.max_speed_mps < 0.0f)
            s->cfg.max_speed_mps = d.max_speed_mps;
        if (s->cfg.timeout_us == 0u)
            s->cfg.timeout_us = d.timeout_us;
    }

    hall_speed_reset(s);
}

bool hall_speed_on_edge(HallSpeedState_t *s, uint32_t edge_us, int8_t dir)
{
    uint32_t period;

    if (s == NULL || !hall_config_ok(&s->cfg))
        return false;

    s->pulse_count++;
    if (dir != 0)
        s->dir = dir;

    /* 超时后的第一个边沿只做重新起算, 不用巨大周期算低速 */
    if (!s->ready ||
        (uint32_t)(edge_us - s->last_edge_us) > s->cfg.timeout_us)
    {
        s->last_edge_us = edge_us;
        s->ready        = true;
        s->valid        = true;
        return true;
    }

    period = edge_us - s->last_edge_us;   /* 无符号回绕安全 */
    s->last_edge_us = edge_us;
    if (period == 0u)
        return false;

    s->period_us = period;
    s->freq_hz   = 1000000.0f / (float)period;
    s->rpm       = s->freq_hz * 60.0f / s->cfg.pulses_per_rev;
    s->speed_mps = s->rpm * s->cfg.wheel_circumference_m / 60.0f;

    if (s->cfg.max_speed_mps > 0.0f)
        s->speed_mps = calc_clampf(s->speed_mps,
                                   -s->cfg.max_speed_mps,
                                   s->cfg.max_speed_mps);

    if (s->dir < 0)
        s->speed_mps = -s->speed_mps;

    s->valid = true;
    return true;
}

bool hall_speed_tick(HallSpeedState_t *s, uint32_t now_us)
{
    if (s == NULL)
        return false;

    if (!s->ready) {
        s->valid = false;
        return false;
    }

    if ((uint32_t)(now_us - s->last_edge_us) > s->cfg.timeout_us)
    {
        s->ready     = false;
        s->valid     = false;
        s->period_us = 0;
        s->freq_hz   = 0.0f;
        s->rpm       = 0.0f;
        s->speed_mps = 0.0f;
        s->dir       = 0;
        return false;
    }

    s->valid = true;
    return true;
}

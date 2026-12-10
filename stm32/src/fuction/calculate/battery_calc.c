/*
 * 电池容量/功率计算 (纯 C)
 * - 三路 INA226: 后二驱动 + 前转向
 * - 库仑计: mAh = A * ms / 3600
 * - 异常数据: NaN/Inf/尖峰/突降零/电压塌陷/采样间隙
 * - 自适应间隔: 大电流或低 SOC 时加快, 变化按比例渐变
 */
#include "calc/battery_calc.h"
#include "calc/calc_guard.h"

#include <math.h>
#include <string.h>

#define BATTERY_AVG_ALPHA   0.1f
#define BATTERY_EPS         1e-6f

typedef enum {
    BAT_CH_OK = 0,
    BAT_CH_ZERO_HOLD,
    BAT_CH_REJECT_FINITE,
    BAT_CH_REJECT_RANGE,
} BatteryChannelResult_t;

static float battery_median3(float a, float b, float c)
{
    float t;

    if (a > b) { t = a; a = b; b = t; }
    if (b > c) { t = b; b = c; c = t; }
    if (a > b) { t = a; a = b; b = t; }
    return b;
}

void battery_calc_default_config(BatteryCalcConfig_t *cfg)
{
    if (cfg == NULL)
        return;

    cfg->nominal_capacity_mah = 2000.0f;
    cfg->voltage_min_v        = 6.0f;    /* 3S 锂电保守下限, 按实际电池组修改 */
    cfg->voltage_max_v        = 13.0f;
    cfg->current_max_a        = 10.0f;
    cfg->zero_epsilon_a       = 0.05f;
    cfg->zero_confirm_samples = 3;
    cfg->max_gap_ms           = 60000;
    cfg->interval_min_ms      = 50;
    cfg->interval_max_ms      = 1000;
    cfg->interval_slew_ratio  = 0.2f;
    cfg->soc_low_pct          = 20.0f;
    cfg->soc_critical_pct     = 5.0f;
}

static bool battery_config_valid(const BatteryCalcConfig_t *cfg)
{
    return cfg != NULL &&
           calc_is_finite(cfg->nominal_capacity_mah) &&
           calc_is_finite(cfg->voltage_min_v) &&
           calc_is_finite(cfg->voltage_max_v) &&
           cfg->nominal_capacity_mah > 0.0f &&
           cfg->voltage_max_v > cfg->voltage_min_v &&
           cfg->current_max_a > 0.0f &&
           cfg->max_gap_ms > 0 &&
           cfg->interval_min_ms > 0 &&
           cfg->interval_max_ms >= cfg->interval_min_ms;
}

void battery_calc_reset(BatteryCalcState_t *s, float initial_used_mah)
{
    if (s == NULL)
        return;

    uint8_t count = s->channel_count;
    BatteryCalcConfig_t cfg = s->cfg;

    memset(s->ch, 0, sizeof(s->ch));
    s->channel_count = count;
    s->cfg = cfg;

    if (!calc_is_finite(initial_used_mah))
        initial_used_mah = 0.0f;

    s->used_mah     = calc_clampf(initial_used_mah, 0.0f, cfg.nominal_capacity_mah);
    s->remaining_mah = cfg.nominal_capacity_mah - s->used_mah;
    s->soc_pct      = (s->remaining_mah / cfg.nominal_capacity_mah) * 100.0f;

    s->pack_voltage_v   = 0.0f;
    s->total_current_a  = 0.0f;
    s->total_power_w    = 0.0f;
    s->avg_load_a       = 0.0f;
    s->est_remaining_min = -1.0f;
    s->interval_ms      = cfg.interval_max_ms;
    s->reject_count     = 0;
    s->zero_hold_count  = 0;
    s->gap_count        = 0;
    s->pack_valid       = false;
    s->sample_valid     = false;
}

void battery_calc_init(BatteryCalcState_t *s,
                       const BatteryCalcConfig_t *cfg,
                       uint8_t channel_count,
                       float initial_used_mah)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));
    battery_calc_default_config(&s->cfg);

    if (battery_config_valid(cfg))
        s->cfg = *cfg;

    if (channel_count == 0)
        channel_count = 1;
    if (channel_count > BATTERY_CALC_MAX_CHANNELS)
        channel_count = BATTERY_CALC_MAX_CHANNELS;

    s->channel_count = channel_count;
    battery_calc_reset(s, initial_used_mah);
}

static bool battery_all_currents_zero(const float *cur, uint8_t count, float eps)
{
    for (uint8_t i = 0; i < count; i++)
    {
        if (!calc_is_finite(cur[i]) || fabsf(cur[i]) > eps)
            return false;
    }
    return true;
}

static BatteryChannelResult_t battery_channel_current(BatteryCalcState_t *s,
                                                      uint8_t i,
                                                      float raw,
                                                      bool all_zero,
                                                      float *out)
{
    BatteryCalcChannel_t *c = &s->ch[i];
    uint32_t confirm = s->cfg.zero_confirm_samples;

    if (confirm == 0)
        confirm = 1;

    if (!calc_is_finite(raw))
    {
        c->zero_count = 0;
        *out = c->valid ? c->last_good_a : 0.0f;
        return BAT_CH_REJECT_FINITE;
    }

    if (fabsf(raw) > s->cfg.current_max_a)
    {
        c->zero_count = 0;
        *out = c->valid ? c->last_good_a : 0.0f;
        return BAT_CH_REJECT_RANGE;
    }

    if (fabsf(raw) <= s->cfg.zero_epsilon_a)
    {
        /* 首次采样或本来就在零附近: 正常零 */
        if (!c->valid || fabsf(c->last_good_a) <= s->cfg.zero_epsilon_a)
        {
            c->last_good_a = 0.0f;
            c->zero_count  = 0;
            c->valid       = true;
            *out = 0.0f;
            return BAT_CH_OK;
        }

        /* 所有通道同时归零: 视为真实空载, 立即接受 */
        if (all_zero)
        {
            c->last_good_a = 0.0f;
            c->zero_count  = 0;
            *out = 0.0f;
            return BAT_CH_OK;
        }

        /* 单路突降零: 保持上次有效值, 连续确认后接受 */
        c->zero_count++;
        if (c->zero_count >= confirm)
        {
            c->last_good_a = 0.0f;
            c->zero_count  = 0;
            *out = 0.0f;
            return BAT_CH_OK;
        }

        *out = c->last_good_a;
        return BAT_CH_ZERO_HOLD;
    }

    c->last_good_a = raw;
    c->zero_count  = 0;
    c->valid       = true;
    *out = raw;
    return BAT_CH_OK;
}

static bool battery_pack_voltage(BatteryCalcState_t *s,
                                 const float *voltages,
                                 uint8_t count,
                                 float *out)
{
    float v[BATTERY_CALC_MAX_CHANNELS];
    uint8_t n = 0;

    for (uint8_t i = 0; i < count; i++)
    {
        float x = voltages[i];

        if (!calc_is_finite(x))
            continue;
        if (x < s->cfg.voltage_min_v || x > s->cfg.voltage_max_v)
            continue;

        v[n++] = x;
    }

    if (n == 0)
        return false;

    if (n == 1)
        *out = v[0];
    else if (n == 2)
        *out = 0.5f * (v[0] + v[1]);
    else
        *out = battery_median3(v[0], v[1], v[2]);

    return calc_is_finite(*out);
}

static void battery_update_interval(BatteryCalcState_t *s)
{
    float max_total = s->cfg.current_max_a * (float)s->channel_count;
    float load_norm = 0.0f;
    float target;
    float ratio;
    float step;
    float next;

    if (max_total > BATTERY_EPS)
        load_norm = calc_clampf(s->avg_load_a / max_total, 0.0f, 1.0f);

    target = (float)s->cfg.interval_max_ms -
             ((float)s->cfg.interval_max_ms - (float)s->cfg.interval_min_ms) * load_norm;

    if (s->soc_pct <= s->cfg.soc_critical_pct)
    {
        target = (float)s->cfg.interval_min_ms;
    }
    else if (s->soc_pct <= s->cfg.soc_low_pct)
    {
        float low = (float)s->cfg.interval_min_ms * 2.0f;
        if (target > low)
            target = low;
    }

    ratio = s->cfg.interval_slew_ratio;
    if (!calc_is_finite(ratio) || ratio <= 0.0f)
        ratio = 0.05f;
    if (ratio > 1.0f)
        ratio = 1.0f;

    step = (float)s->interval_ms * ratio;
    if (step < 1.0f)
        step = 1.0f;

    next = calc_slewf((float)s->interval_ms, target, step);
    next = calc_clampf(next,
                       (float)s->cfg.interval_min_ms,
                       (float)s->cfg.interval_max_ms);

    s->interval_ms = (uint32_t)(next + 0.5f);
}

BatterySampleStatus_t battery_calc_update(BatteryCalcState_t *s,
                                          const float *voltages_v,
                                          const float *currents_a,
                                          uint8_t count,
                                          uint32_t dt_ms)
{
    bool any_finite_err = false;
    bool any_range_err  = false;
    bool any_zero_hold  = false;
    bool all_zero;
    bool pack_ok;
    float total = 0.0f;
    float pack_v = 0.0f;
    float dt_int;
    BatterySampleStatus_t status = BATTERY_SAMPLE_OK;

    if (s == NULL || voltages_v == NULL || currents_a == NULL)
        return BATTERY_SAMPLE_REJECTED_ARG;

    if (count == 0 || count > BATTERY_CALC_MAX_CHANNELS || count != s->channel_count)
        return BATTERY_SAMPLE_REJECTED_ARG;

    all_zero = battery_all_currents_zero(currents_a, count, s->cfg.zero_epsilon_a);

    for (uint8_t i = 0; i < count; i++)
    {
        float used = 0.0f;
        BatteryChannelResult_t r = battery_channel_current(s, i, currents_a[i],
                                                           all_zero, &used);

        total += used;

        if (r == BAT_CH_ZERO_HOLD)
            any_zero_hold = true;
        else if (r == BAT_CH_REJECT_FINITE)
            any_finite_err = true;
        else if (r == BAT_CH_REJECT_RANGE)
            any_range_err = true;
    }

    pack_ok = battery_pack_voltage(s, voltages_v, count, &pack_v);

    s->total_current_a = total;
    s->pack_voltage_v  = pack_v;
    s->pack_valid      = pack_ok;
    s->total_power_w   = pack_ok ? (pack_v * total) : 0.0f;

    if (!pack_ok)
    {
        s->reject_count++;
        s->sample_valid = false;
        battery_update_interval(s);
        return BATTERY_SAMPLE_REJECTED_VOLTAGE;
    }

    if (any_finite_err)
        status = BATTERY_SAMPLE_REJECTED_FINITE;
    else if (any_range_err)
        status = BATTERY_SAMPLE_REJECTED_CURRENT;
    else if (any_zero_hold)
        status = BATTERY_SAMPLE_ZERO_HOLD;

    if (any_finite_err || any_range_err)
        s->reject_count++;
    if (any_zero_hold)
        s->zero_hold_count++;

    if (dt_ms > 0)
    {
        uint32_t dt_used = dt_ms;

        if (dt_used > s->cfg.max_gap_ms)
        {
            dt_used = s->cfg.max_gap_ms;
            s->gap_count++;
            if (status == BATTERY_SAMPLE_OK)
                status = BATTERY_SAMPLE_GAP;
        }

        dt_int = (float)dt_used;

        /* 保留通道异常时仍用最后有效值积分, 避免单传感器故障导致漏计 */
        s->used_mah += total * dt_int / 3600.0f;
        s->used_mah = calc_clampf(s->used_mah, 0.0f, s->cfg.nominal_capacity_mah);
        s->remaining_mah = s->cfg.nominal_capacity_mah - s->used_mah;
        s->soc_pct = (s->remaining_mah / s->cfg.nominal_capacity_mah) * 100.0f;

        s->avg_load_a += BATTERY_AVG_ALPHA * (fabsf(total) - s->avg_load_a);
        if (!calc_is_finite(s->avg_load_a))
            s->avg_load_a = 0.0f;

        if (s->avg_load_a > BATTERY_EPS)
            s->est_remaining_min = s->remaining_mah / (s->avg_load_a * 1000.0f) * 60.0f;
        else
            s->est_remaining_min = -1.0f;

        if (!calc_is_finite(s->est_remaining_min))
            s->est_remaining_min = -1.0f;
    }

    s->sample_valid = true;
    battery_update_interval(s);
    return status;
}

uint32_t battery_calc_next_interval_ms(const BatteryCalcState_t *s)
{
    if (s == NULL)
        return 0;
    return s->interval_ms;
}

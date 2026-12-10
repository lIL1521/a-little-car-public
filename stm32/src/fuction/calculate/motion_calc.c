/*
 * 运动学计算 (纯 C)
 * - 编码器计数 → 电机 rpm → 输出轴 rpm → 线速度
 * - 差速/转向混控
 * - 异常: dt=0 / 计数跳变 / 配置非法
 */
#include "calc/motion_calc.h"
#include "calc/calc_guard.h"

#include <math.h>
#include <string.h>

#define MOTION_PI 3.14159265358979f

static bool motion_config_ok(const MotionCalcConfig_t *cfg)
{
    return cfg != NULL &&
           calc_is_finite(cfg->gear_ratio) &&
           calc_is_finite(cfg->encoder_cpr) &&
           calc_is_finite(cfg->output_circumference_m) &&
           calc_is_finite(cfg->no_load_output_rpm) &&
           cfg->gear_ratio > 0.0f &&
           cfg->encoder_cpr > 0.0f &&
           cfg->output_circumference_m > 0.0f &&
           cfg->no_load_output_rpm > 0.0f;
}

void motion_calc_init(MotionCalcState_t *s, const MotionCalcConfig_t *cfg)
{
    if (s == NULL)
        return;

    memset(s, 0, sizeof(*s));

    if (!motion_config_ok(cfg))
        return;

    s->cfg = *cfg;
    s->config_valid = true;
}

float motion_calc_max_linear_mps(const MotionCalcConfig_t *cfg)
{
    if (!motion_config_ok(cfg))
        return 0.0f;

    return cfg->no_load_output_rpm * cfg->output_circumference_m / 60.0f;
}

bool motion_calc_update(MotionCalcState_t *s, int32_t delta_counts, uint32_t dt_ms)
{
    float counts_per_s;
    float max_linear;
    float linear;

    if (s == NULL || !s->config_valid || dt_ms == 0)
    {
        if (s != NULL)
        {
            s->valid = false;
            s->reject_count++;
        }
        return false;
    }

    /* 计数率跳变检测: 防止编码器丢帧/毛刺造成速度尖峰 */
    if (s->cfg.max_count_rate > 0.0f)
    {
        float rate = fabsf((float)delta_counts) * 1000.0f / (float)dt_ms;
        if (!calc_is_finite(rate) || rate > s->cfg.max_count_rate)
        {
            s->valid = false;
            s->reject_count++;
            return false;
        }
    }

    counts_per_s = (float)delta_counts * 1000.0f / (float)dt_ms;
    s->rpm_motor  = counts_per_s * 60.0f / s->cfg.encoder_cpr;
    s->rpm_output = s->rpm_motor / s->cfg.gear_ratio;
    s->linear_mps = s->rpm_output * s->cfg.output_circumference_m / 60.0f;
    s->direction  = (int8_t)calc_signf((float)delta_counts);

    max_linear = motion_calc_max_linear_mps(&s->cfg);
    linear = s->linear_mps;

    if (!calc_is_finite(linear) || max_linear <= 0.0f)
    {
        s->rpm_motor = 0.0f;
        s->rpm_output = 0.0f;
        s->linear_mps = 0.0f;
        s->duty = 0.0f;
        s->direction = 0;
        s->valid = false;
        s->reject_count++;
        return false;
    }

    s->duty = calc_clampf(linear / max_linear, -1.0f, 1.0f);
    s->valid = true;
    return true;
}

float motion_calc_duty_from_linear(const MotionCalcConfig_t *cfg, float target_mps)
{
    float max_linear = motion_calc_max_linear_mps(cfg);

    if (max_linear <= 0.0f || !calc_is_finite(target_mps))
        return 0.0f;

    return calc_clampf(target_mps / max_linear, -1.0f, 1.0f);
}

float motion_pitch_circumference(float module_mm, uint16_t teeth)
{
    if (!calc_is_finite(module_mm) || module_mm <= 0.0f || teeth == 0)
        return 0.0f;

    return MOTION_PI * module_mm * (float)teeth / 1000.0f;
}

bool motion_mix_differential(float forward, float turn, float *left, float *right)
{
    if (left == NULL || right == NULL)
        return false;

    if (!calc_is_finite2(forward, turn))
    {
        *left = 0.0f;
        *right = 0.0f;
        return false;
    }

    *left  = calc_clampf(forward - turn, -1.0f, 1.0f);
    *right = calc_clampf(forward + turn, -1.0f, 1.0f);
    return true;
}

bool motion_mix_steer(float forward, float steer, float *drive, float *steering)
{
    if (drive == NULL || steering == NULL)
        return false;

    if (!calc_is_finite2(forward, steer))
    {
        *drive = 0.0f;
        *steering = 0.0f;
        return false;
    }

    *drive    = calc_clampf(forward, -1.0f, 1.0f);
    *steering = calc_clampf(steer, -1.0f, 1.0f);
    return true;
}

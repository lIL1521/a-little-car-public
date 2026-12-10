#ifndef CALC_GUARD_H
#define CALC_GUARD_H

#include <math.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 计算模块公共守卫 (纯 C, 不依赖 HAL/Arduino/FreeRTOS)
 * 所有计算模块共用: 有限性检查 / 限幅 / 斜率限制 / 符号
 * ================================================================ */

static inline bool calc_is_finite(float v)
{
    return isfinite(v) != 0;
}

static inline bool calc_is_finite2(float a, float b)
{
    return calc_is_finite(a) && calc_is_finite(b);
}

static inline bool calc_is_finite3(const float v[3])
{
    return calc_is_finite(v[0]) && calc_is_finite(v[1]) && calc_is_finite(v[2]);
}

static inline float calc_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline float calc_absf(float v)
{
    return fabsf(v);
}

static inline int calc_signf(float v)
{
    return (v > 0.0f) - (v < 0.0f);
}

/* 每次最多变化 max_step, 用于频率/占空比渐变 */
static inline float calc_slewf(float current, float target, float max_step)
{
    float d = target - current;

    if (d >  max_step) d =  max_step;
    if (d < -max_step) d = -max_step;
    return current + d;
}

#ifdef __cplusplus
}
#endif

#endif /* CALC_GUARD_H */

#ifndef HALL_SPEED_CALC_H
#define HALL_SPEED_CALC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 霍尔方波测速 (纯 C, 主机可测)
 * - 边沿时间戳 → 周期 → 频率 → 转速 → 线速度
 * - A/B 正交: 每边沿注入方向, 速度带符号
 * - 时间戳由调用方采集注入 (本模块不碰 HAL)
 * ================================================================ */

typedef struct {
    float pulses_per_rev;         /* 每转脉冲数 = 磁钢数 (>0) */
    float wheel_circumference_m;  /* 轮周长 (m, >0) */
    float max_speed_mps;          /* 物理限幅 (<=0 关闭) */
    uint32_t timeout_us;          /* 无脉冲超时 (0 取默认 500ms) */
} HallSpeedConfig_t;

typedef struct {
    HallSpeedConfig_t cfg;
    uint32_t pulse_count;   /* 累计上升沿 */
    uint32_t last_edge_us;  /* 最近上升沿时间戳 */
    uint32_t period_us;     /* 最近周期 */
    float freq_hz;
    float rpm;
    float speed_mps;        /* 带符号线速度 (dir<0 时为负) */
    int8_t dir;             /* +1/-1, 0=方向未知 */
    bool ready;             /* 已有两个边沿, 周期有效 */
    bool valid;             /* 数据未超时 */
} HallSpeedState_t;

/* cfg 为 NULL 时取默认值 (pulses_per_rev=1, 周长 0.204m) */
void hall_speed_init(HallSpeedState_t *s, const HallSpeedConfig_t *cfg);

/* 清空累计量与估计 (保留 cfg) */
void hall_speed_reset(HallSpeedState_t *s);

/* 注入一个边沿时间戳 (µs) 与方向 (+1/-1, 0=保持上次方向); 返回 false: 入参非法 */
bool hall_speed_on_edge(HallSpeedState_t *s, uint32_t edge_us, int8_t dir);

/* 周期调用: 超时则速度归零并置 valid=false */
bool hall_speed_tick(HallSpeedState_t *s, uint32_t now_us);

#ifdef __cplusplus
}
#endif

#endif /* HALL_SPEED_CALC_H */

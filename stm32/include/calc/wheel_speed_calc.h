#ifndef WHEEL_SPEED_CALC_H
#define WHEEL_SPEED_CALC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 霍尔轮速估计 (纯 C, 主机可测)
 * - 计数增量 → 电机 rpm → 输出轴 rpm → 线速度 (m/s)
 * - 一维卡尔曼 (匀速模型) 平滑低分辨率霍尔在低速时的离散噪声
 *   predict: v 不变, p += q
 *   update : K = p/(p+r), v += K*(z-v), p = (1-K)*p
 * - 计数由调用方采集并注入 (本模块不碰 HAL)
 * ================================================================ */

typedef struct {
    float encoder_cpr;            /* 电机轴每转计数(四倍频后), 后轮 e.g. 44 */
    float gear_ratio;             /* JGB37-520: 18.8 */
    float wheel_circumference_m;  /* 后轮周长 */
    float max_speed_mps;          /* 物理上限, 超出按限幅 (<=0 关闭) */
    float kf_q;                   /* 过程噪声 (速度²), 默认 1e-4 */
    float kf_r;                   /* 观测噪声 (速度²), 默认 1e-2 */
} WheelSpeedConfig_t;

typedef struct {
    WheelSpeedConfig_t cfg;
    float v_mps;        /* 卡尔曼估计 */
    float v_raw_mps;    /* 本帧观测值 */
    float p_var;        /* 估计方差 */
    bool  ready;        /* 首帧用观测值直接初始化 */
    bool  valid;        /* 本次更新有效 */
} WheelSpeedState_t;

/* cfg 为 NULL 时取默认值 (仅 cpr/ratio/周长需由调用方按实车覆盖) */
void wheel_speed_init(WheelSpeedState_t *s, const WheelSpeedConfig_t *cfg);

/* 保留 cfg, 清空估计与方差 */
void wheel_speed_reset(WheelSpeedState_t *s);

/* delta_counts: 带符号计数增量; dt_s: 采样间隔 (>0)
 * 返回 false: 入参非法/配置非法, 状态不推进 */
bool wheel_speed_update(WheelSpeedState_t *s,
                        int32_t delta_counts,
                        float dt_s,
                        float *v_mps);

#ifdef __cplusplus
}
#endif

#endif /* WHEEL_SPEED_CALC_H */

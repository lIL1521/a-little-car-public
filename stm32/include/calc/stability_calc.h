#ifndef STABILITY_CALC_H
#define STABILITY_CALC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 车身稳定 + 堵转保护 (纯 C, 主机可测)
 *
 * 稳定: steer_trim = clamp(k_yaw*yaw_rate + k_roll*roll, ±trim_limit)
 *       IMU 门控: imu_ok==false 或 imu_age_s > imu_max_age_s
 *                 -> 立即归零 trim 且不走低通(防陈旧姿态污染实时轮速环)
 * 堵转: |I| > i_stall_a 且 |v| < v_stall_mps 且 |duty| > duty_min
 *       持续 hold_s -> STAB_FAULT_STALL
 * ================================================================ */

#define STAB_FAULT_NONE  0u
#define STAB_FAULT_STALL (1u << 0)

typedef struct {
    float  yaw_rate_rps;   /* 横摆角速度 rad/s */
    float  roll_rad;       /* 侧倾角 */
    float  pitch_rad;      /* 俯仰角 */
    float  speed_mps;      /* 车速, <0 = 未知 */
    int8_t dir;            /* 运动方向 -1/0/+1 */
    bool   imu_ok;         /* 传感器数据是否有效 */
    float  imu_age_s;      /* 数据龄期(秒), <0 = 未知 -> 按陈旧处理 */
} StabilityInput_t;

typedef struct {
    float steer_trim;      /* 转向修正 -1..1 */
    float duty_trim_l;     /* 左轮占空修正 */
    float duty_trim_r;     /* 右轮占空修正 */
    bool  valid;           /* 修正量是否可信; 当前恒 false */
} StabilityOutput_t;

typedef struct {
    float k_yaw;           /* 横摆反馈增益, 默认 0.05 待标定 */
    float k_roll;          /* 侧倾反馈增益, 默认 0.05 待标定 */
    float trim_limit;      /* 修正量上限, 默认 0.20 */
    float lpf_alpha;       /* 输出低通 0..1, 默认 0.70 */
    float imu_max_age_s;   /* 龄期上限, 默认 0.60 (手机 IMU 实测可达 0.5s) */
} StabilityConfig_t;

typedef struct {
    StabilityConfig_t cfg;
    float trim_lpf;
    bool  enabled;
} StabilityCtx_t;

/* cfg 为 NULL 时取默认值 */
void stability_calc_init(StabilityCtx_t *s, const StabilityConfig_t *cfg);
void stability_calc_reset(StabilityCtx_t *s);

/* IMU 有效且新鲜时输出稳定修正; 否则 trim 立即归零, valid=false
 * ok=false: 入参非法(dt<=0/NaN/Inf) 或指针为空 */
void stability_calc_update(StabilityCtx_t *s,
                           const StabilityInput_t *in,
                           float dt_s,
                           StabilityOutput_t *out,
                           bool *ok);

/* ---- 堵转保护 (电流由调用方注入) ---- */
typedef struct {
    float i_stall_a;    /* 2.50 堵转电流阈值 */
    float v_stall_mps;  /* 0.05 判定为堵转的轮速上限 */
    float duty_min;     /* 0.20 低于此占空不判堵转(静止待机) */
    float hold_s;       /* 0.50 持续多久才置 FAULT */
} StallGuardConfig_t;

typedef struct {
    StallGuardConfig_t cfg;
    float    over_s;    /* 持续超阈时长 */
    uint32_t fault;     /* STAB_FAULT_* 掩码 */
    bool     stalled;
} StallGuardState_t;

void stall_guard_init(StallGuardState_t *s, const StallGuardConfig_t *cfg);
void stall_guard_reset(StallGuardState_t *s);

/* 单步: 返回当前故障掩码 (0 = 正常) */
uint32_t stall_guard_step(StallGuardState_t *s,
                          float current_a,
                          float speed_mps,
                          float duty_cmd,
                          float dt_s,
                          bool *ok);

#ifdef __cplusplus
}
#endif

#endif /* STABILITY_CALC_H */

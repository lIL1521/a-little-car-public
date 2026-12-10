#ifndef ABS_BRAKE_H
#define ABS_BRAKE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * ABS 点刹 + 反向切换 (纯 C, 主机可测, 不依赖 HAL)
 *
 * 触发: 目标方向与注入的当前转动方向相反, 或目标为 0 (驻车刹车)
 * 过程: 反向点刹, 频率与力度随 |v| 升高而升高, 力度随时间衰减(惯性处理);
 *       |v| < v_stop_mps 后结束点刹 -> 换向 (目标非零) / 保持 (目标为零)
 * 终止: 刹车期间目标方向翻回原方向并持续 confirm_s -> 立即停止刹车并直通
 * 保护: 超过 timeout_s 仍未停 -> ABS_TIMEOUT, 撤力输出 0, 直到目标离开反向
 *
 * 约定 (调用方注入, 预留编码器/IMU 反馈):
 *   cur_dir        -1/0/+1, 0 = 方向未知
 *   cur_speed_mps  >=0 有效, <0 = 速度未知 (按 v_max_mps*0.5 估算)
 * ================================================================ */

typedef struct {
    float v_stop_mps;        /* 0.10 结束点刹的低速阈值 (<0.1 断开刹车) */
    float v_max_mps;         /* 1.00 频率/力度映射上限 */
    float freq_min_hz;       /* 4.0  低速点刹频率 */
    float freq_max_hz;       /* 16.0 高速点刹频率 */
    float duty_min;          /* 0.20 低速点刹占空(幅值) */
    float duty_max;          /* 0.80 高速点刹占空(幅值) */
    float duty_decay_per_s;  /* 0.25 每秒衰减(惯性处理: 越刹越轻) */
    float duty_floor;        /* 0.30 衰减下限 */
    float on_ratio;          /* 0.50 点刹通断比 */
    float min_pulse_s;       /* 0.02 最小通/断脉宽 */
    float timeout_s;         /* 3.00 单次刹车上限 */
    float confirm_s;         /* 1.00 反向指令确认时长(防抖) */
    float hold_duty;         /* 0.00 停稳后保持占空(0=不施加制动) */
} AbsBrakeConfig_t;

typedef enum {
    ABS_IDLE = 0,   /* 直通指令 */
    ABS_BRAKING,    /* 点刹中 */
    ABS_HOLD,       /* 已停稳, 输出 hold_duty 并保持 */
    ABS_TIMEOUT     /* 超时保护, 输出 0 直到目标离开反向 */
} AbsBrakeState_t;

typedef struct {
    AbsBrakeConfig_t cfg;
    AbsBrakeState_t  state;
    int8_t brake_dir;        /* 制动方向 = -刹车前转动方向 */
    int8_t last_target_dir;  /* 最近一次生效的指令方向 */
    float  phase_s;          /* 点刹相位 */
    float  elapsed_s;        /* 本次刹车已用时长 */
    float  rev_confirm_s;    /* 反向指令累计时长 */
    float  duty_scale;       /* 惯性衰减系数 */
} AbsBrakeCtx_t;

/* cfg 为 NULL 时取默认值; 非法/零字段按默认值兜底 */
void abs_brake_init(AbsBrakeCtx_t *s, const AbsBrakeConfig_t *cfg);

/* 复位状态机, 保留 cfg */
void abs_brake_reset(AbsBrakeCtx_t *s);

/* 单步推进, 返回应施加的占空比 [-1, 1]
 * ok=false: 入参非法(dt<=0/NaN/Inf) 或 s 为空, 状态不推进, 返回 0 */
float abs_brake_update(AbsBrakeCtx_t *s,
                       int8_t target_dir,
                       float target_mag,
                       int8_t cur_dir,
                       float cur_speed_mps,
                       float dt_s,
                       bool *ok);

#ifdef __cplusplus
}
#endif

#endif /* ABS_BRAKE_H */

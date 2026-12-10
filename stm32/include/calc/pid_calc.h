#ifndef PID_CALC_H
#define PID_CALC_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 通用 PID (纯函数, 主机可测)
 * - 微分先行: 对测量值求导, 避免设定值突变冲击
 * - 条件积分抗饱和 + 积分项限幅
 * - 非法输入(dt<=0/NaN/Inf): 返回 0, ok=false, 状态不推进
 * ================================================================ */

typedef struct {
    float kp;
    float ki;
    float kd;
    float out_min;
    float out_max;
    float integral_limit;   /* 积分项绝对值上限(输出单位), 0=不限 */
    float deriv_lpf_alpha;  /* 微分低通 0..1, 0=不滤波 */
} PidCalcConfig_t;

typedef struct {
    PidCalcConfig_t cfg;
    float integral;   /* ∫e dt */
    float prev_meas;
    float deriv;      /* 滤波后微分 */
    bool first;
} PidCalcState_t;

void pid_calc_init(PidCalcState_t *s, const PidCalcConfig_t *cfg);
void pid_calc_reset(PidCalcState_t *s);

float pid_calc_step(PidCalcState_t *s,
                    float setpoint,
                    float meas,
                    float dt_s,
                    bool *ok);

#ifdef __cplusplus
}
#endif

#endif /* PID_CALC_H */

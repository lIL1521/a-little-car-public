#ifndef MOTION_CALC_H
#define MOTION_CALC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 运动学计算 (纯函数, 主机可测)
 *
 * 后二驱动: JGB37-520, 减速比 18.8, 空载 530 rpm, 霍尔轮速
 * 前转向:   N20,      减速比 42,   空载 381 rpm, 无轮速
 * 齿条模数 0.5, 长度 63 mm, 齿轮直径待定
 *
 * 编码器计数 → 电机 rpm → 输出轴 rpm → 线速度
 * 另含差速混控与转向直通混控
 * ================================================================ */

typedef struct {
    float gear_ratio;             /* 电机转数 / 输出轴转数, e.g. 18.8 */
    float encoder_cpr;            /* 电机轴每转计数(四倍频后), e.g. 44 */
    float output_circumference_m; /* 输出轴每转行程(轮周长或齿条节圆周长), m */
    float no_load_output_rpm;     /* 输出轴空载转速, e.g. 530 */
    float max_count_rate;         /* 合理计数率上限 counts/s, <=0 关闭 */
} MotionCalcConfig_t;

typedef struct {
    MotionCalcConfig_t cfg;
    float rpm_motor;
    float rpm_output;
    float linear_mps;
    float duty;        /* -1..1 前馈占空比 */
    int8_t direction;  /* -1 / 0 / +1 */
    bool config_valid;
    bool valid;        /* 本次更新有效 */
    uint32_t reject_count;
} MotionCalcState_t;

void motion_calc_init(MotionCalcState_t *s, const MotionCalcConfig_t *cfg);

/* delta_counts: 带符号计数增量; dt_ms: 采样间隔 */
bool motion_calc_update(MotionCalcState_t *s, int32_t delta_counts, uint32_t dt_ms);

float motion_calc_max_linear_mps(const MotionCalcConfig_t *cfg);
float motion_calc_duty_from_linear(const MotionCalcConfig_t *cfg, float target_mps);

/* 齿条/齿轮节圆周长: module_mm 模数, teeth 齿数; 返回 m, 参数非法返回 0 */
float motion_pitch_circumference(float module_mm, uint16_t teeth);

/* 后二差速: y=1 前进, x=1 左转 → left=y-x, right=y+x, 限幅 [-1,1] */
bool motion_mix_differential(float forward, float turn, float *left, float *right);

/* 前轮转向: drive=y, steering=x, 限幅 [-1,1] */
bool motion_mix_steer(float forward, float steer, float *drive, float *steering);

#ifdef __cplusplus
}
#endif

#endif /* MOTION_CALC_H */

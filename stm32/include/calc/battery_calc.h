#ifndef BATTERY_CALC_H
#define BATTERY_CALC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 电池容量/功率计算 (纯函数, 主机可测)
 *
 * 输入: 最多 3 路 INA226 总线电压 + 电流
 *       (后二驱动 JGB37-520 + 前转向 N20, 各一路)
 * 输出: 总电流/总功率/已用 mAh/剩余 mAh/SOC/剩余时间估计
 *       以及自适应采样(控制分配)间隔建议
 *
 * 异常策略:
 *   - NaN/Inf/超量程电流: 拒绝本帧, 保持最后有效值
 *   - 单路电流突然归零: 连续 zero_confirm_samples 帧确认后接受
 *   - 全部电流为零: 视为真实空载, 立即接受
 *   - 电压 NaN/超范围: 本帧不积分, pack_valid=false
 *   - dt 过大: 按 max_gap_ms 截断并置 GAP 状态
 *   - 电流方向: 有符号, 正=放电, 负=充电/回馈
 * ================================================================ */

#define BATTERY_CALC_MAX_CHANNELS 3

typedef enum {
    BATTERY_SAMPLE_OK = 0,             /* 正常 */
    BATTERY_SAMPLE_REJECTED_ARG,       /* 参数/通道数非法 */
    BATTERY_SAMPLE_REJECTED_FINITE,    /* 电流 NaN/Inf */
    BATTERY_SAMPLE_REJECTED_VOLTAGE,   /* 电压全无效/超范围 */
    BATTERY_SAMPLE_REJECTED_CURRENT,   /* 电流超量程(尖峰) */
    BATTERY_SAMPLE_ZERO_HOLD,          /* 电流突降零, 暂用上次有效值 */
    BATTERY_SAMPLE_GAP,                /* 采样间隔过大, 已截断积分 */
} BatterySampleStatus_t;

typedef struct {
    float nominal_capacity_mah;    /* 标称容量, e.g. 2000 */
    float voltage_min_v;           /* 电池组最低电压 */
    float voltage_max_v;           /* 电池组最高电压 */
    float current_max_a;           /* 单路电流合理上限(绝对值) */
    float zero_epsilon_a;          /* |I| 低于此值视为零 */
    uint32_t zero_confirm_samples; /* 突降零确认帧数, >=1 */
    uint32_t max_gap_ms;           /* 最大积分间隔, 超过则截断 */
    uint32_t interval_min_ms;      /* 自适应间隔下限 */
    uint32_t interval_max_ms;      /* 自适应间隔上限 */
    float interval_slew_ratio;     /* 每帧最大变化比例 (0..1] */
    float soc_low_pct;             /* 低电量阈值 */
    float soc_critical_pct;        /* 临界电量阈值 */
} BatteryCalcConfig_t;

typedef struct {
    float last_good_a;      /* 最后有效电流 */
    uint32_t zero_count;    /* 连续零确认计数 */
    bool valid;             /* 是否已有有效样本 */
} BatteryCalcChannel_t;

typedef struct {
    BatteryCalcConfig_t cfg;
    BatteryCalcChannel_t ch[BATTERY_CALC_MAX_CHANNELS];
    uint8_t channel_count;

    float pack_voltage_v;   /* 多路中值后的电池组电压 */
    float total_current_a;  /* 三路电流之和(含保持值) */
    float total_power_w;
    float used_mah;         /* 已用容量(放电增加, 充电减少) */
    float remaining_mah;
    float soc_pct;
    float avg_load_a;       /* 总电流绝对值 EMA, 用于剩余时间预测 */
    float est_remaining_min;/* 预计剩余分钟, -1 = 未知/无负载 */

    uint32_t interval_ms;   /* 自适应采样/控制间隔建议 */
    uint32_t reject_count;
    uint32_t zero_hold_count;
    uint32_t gap_count;

    bool pack_valid;        /* 本帧电压有效 */
    bool sample_valid;      /* 本帧已更新状态(可能含保持值) */
} BatteryCalcState_t;

void battery_calc_default_config(BatteryCalcConfig_t *cfg);

void battery_calc_init(BatteryCalcState_t *s,
                       const BatteryCalcConfig_t *cfg,
                       uint8_t channel_count,
                       float initial_used_mah);

void battery_calc_reset(BatteryCalcState_t *s, float initial_used_mah);

/* voltages_v / currents_a 长度均为 count, 与 INA226 通道一一对应 */
BatterySampleStatus_t battery_calc_update(BatteryCalcState_t *s,
                                          const float *voltages_v,
                                          const float *currents_a,
                                          uint8_t count,
                                          uint32_t dt_ms);

uint32_t battery_calc_next_interval_ms(const BatteryCalcState_t *s);

#ifdef __cplusplus
}
#endif

#endif /* BATTERY_CALC_H */

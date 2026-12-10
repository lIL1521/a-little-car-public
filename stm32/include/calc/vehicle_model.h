#ifndef VEHICLE_MODEL_H
#define VEHICLE_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 平板车离线运动学模型 (纯 C, 主机可测)
 *
 * 布局: 后轴双驱 (A=左后, B=右后) + 前轴阿克曼转向
 * 坐标: x 前进, y 向左, yaw 逆时针为正 (m / rad)
 * 命令: y=1 前进, x=1 左转, 均限幅 [-1,1]
 *
 * 前转向正常: yaw = v*tan(steer)/L, 后轮按几何差速
 * 前转向失效: 纯后轮差速, yaw = (v_r - v_l)/W
 *
 * 车辆参数 (待实测替换): L=轴距, W=后轮距, 轮周长, 18.8 减速比,
 * 霍尔 CPR, 后轮空载 530 rpm; 前 N20 42:1 / 381 rpm 仅作转向速率约束。
 * 齿条: 模数 0.5, 长 63 mm, 齿轮直径待定 -> rack/角度换算参数化。
 * ================================================================ */

#define VEHICLE_PI  3.14159265358979f
#define VEHICLE_EPS 1e-6f

typedef enum {
    VEHICLE_STEER_ACKERMANN  = 0,
    VEHICLE_STEER_DIFFERENTIAL = 1, /* 前转向失效, 纯后轮差速 */
} VehicleSteerMode_t;

typedef enum {
    VEHICLE_FAULT_NONE            = 0u,
    VEHICLE_FAULT_CMD_INVALID     = 1u << 0, /* NaN/Inf 命令 */
    VEHICLE_FAULT_CMD_TIMEOUT     = 1u << 1, /* 指令失联 */
    VEHICLE_FAULT_ENCODER_TIMEOUT = 1u << 2, /* 轮速反馈失联 */
    VEHICLE_FAULT_ENCODER_STUCK   = 1u << 3, /* 有驱动但计数不变 */
    VEHICLE_FAULT_ENCODER_SPIKE   = 1u << 4, /* 计数率超限 */
    VEHICLE_FAULT_IMU_INVALID     = 1u << 5, /* IMU 数据非法/失联 */
    VEHICLE_FAULT_LINK_LOST       = 1u << 6, /* 总线失联 */
    VEHICLE_FAULT_STEER           = 1u << 7, /* 前转向不可用 */
} VehicleFault_t;

typedef struct {
    float wheelbase_m;           /* L: 前轴到后轴 */
    float track_m;               /* W: 后轮距 */
    float max_steer_rad;         /* 前轮最大转角 (车体中心) */
    float steer_rate_rad_s;      /* 转向执行器最大角速度 */
    float max_speed_mps;         /* 车体最大线速度 (空载) */
    float wheel_circumference_m; /* 后轮周长 */
    float gear_ratio;            /* JGB37-520: 18.8 */
    float encoder_cpr;           /* 电机轴每转计数(四倍频后) */
    float speed_tau_s;           /* 一阶速度响应; <=0 表示立即响应 */
} VehicleModelConfig_t;

typedef struct {
    VehicleModelConfig_t cfg;

    float x_m;
    float y_m;
    float yaw_rad;
    float v_mps;               /* 车体纵向速度 */
    float yaw_rate_rad_s;
    float steer_rad;           /* 已限速的实际前轮转角 */
    float steer_inner_rad;     /* 阿克曼内轮转角 */
    float steer_outer_rad;     /* 阿克曼外轮转角 */
    float v_left_mps;          /* 左后轮线速度 */
    float v_right_mps;         /* 右后轮线速度 */
    float v_front_inner_mps;
    float v_front_outer_mps;

    int32_t counts_left;       /* 累计编码器计数(电机轴) */
    int32_t counts_right;
    float   count_accum_left;  /* 浮点累加, 避免每步取整误差 */
    float   count_accum_right;

    VehicleSteerMode_t steer_mode;
    uint32_t injected_faults;  /* 注入的故障掩码 */
    uint32_t fault_flags;      /* 本帧生效故障 */
    uint32_t step_count;
    bool valid;
} VehicleModelState_t;

typedef struct {
    float y; /* 前进 -1..1 */
    float x; /* 左转 -1..1 */
} VehicleCmd_t;

void vehicle_model_init(VehicleModelState_t *s, const VehicleModelConfig_t *cfg);

/* 归一化命令步进; cmd=NULL 视为指令超时, 失效滑行到停 */
bool vehicle_model_step(VehicleModelState_t *s, const VehicleCmd_t *cmd, uint32_t dt_ms);

/* 闭环用: 直接给左右占空比 + 前轮转角命令 (归一化 -1..1) */
bool vehicle_model_step_actuators(VehicleModelState_t *s,
                                  float duty_left,
                                  float duty_right,
                                  float steer_norm,
                                  uint32_t dt_ms);

/* 故障/失联注入: 传 0 清除. 用于离线异常模拟 */
void vehicle_model_inject_faults(VehicleModelState_t *s, uint32_t fault_mask);

/* 编码器计数增量 → 左右轮线速度 (m/s), 用于轮速闭环 */
bool vehicle_model_speed_from_counts(const VehicleModelState_t *s,
                                     int32_t delta_left,
                                     int32_t delta_right,
                                     uint32_t dt_ms,
                                     float *v_left_mps,
                                     float *v_right_mps);

/* 齿条位移 ↔ 前轮转角: s = r*δ, r = 齿轮节圆半径 */
float vehicle_rack_to_steer_rad(float rack_m, float pinion_pitch_diameter_m);
float vehicle_steer_to_rack_m(float steer_rad, float pinion_pitch_diameter_m);

#ifdef __cplusplus
}
#endif

#endif /* VEHICLE_MODEL_H */

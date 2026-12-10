#ifndef CMD_MOTION_CONTROL_H
#define CMD_MOTION_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#include "calc/abs_brake.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 控制指令下发层 (指令 -> ABS/稳定 -> 左右轮占空)
 * - 输入: UART CMD_MOVE 拆解出的 4 个字段 (调用方转换后提交)
 * - 输出: 左右电机占空比 -1..1, 供 motor 任务消费
 * - 本模块不直接读写硬件, 也不启动任务: 入口由调用方驱动
 *
 * 当前未接入主流程 (main.cpp / uart_control.cpp 未调用), 仅保留入口
 * ================================================================ */

typedef struct {
    float speed;      /* 速度 (语义待定, 暂未参与运算) */
    float speed_x;    /* X 速度 (语义待定, 暂未参与运算) */
    float speed_y;    /* Y 速度: 纵向油门/占空 -1..1 (沿用 motor_test 语义) */
    float steering;   /* 转向 -1..1 */
} CmdMotionInput_t;

typedef struct {
    float           duty_l;
    float           duty_r;
    AbsBrakeState_t abs_state;
    bool            abs_ok;
    float           steer_trim;         /* 稳定层输出, 已叠加到转向 */
    uint32_t        faults;             /* CMD_MOTION_FAULT_* */
    bool            speed_loop_active;  /* true=PI 接管, false=ABS 旁路 */
} CmdMotionOut_t;

#define CMD_MOTION_FAULT_NONE  0u
#define CMD_MOTION_FAULT_STALL (1u << 0)

/* 闭环反馈输入 (全部由调用方采集注入) */
typedef struct {
    float  v_left_mps;   /* 左后轮估速 */
    float  v_right_mps;  /* 右后轮估速 */
    int8_t cur_dir;      /* -1/0/+1, 0 = 由轮速符号推断 */
    float  current_a;    /* 母线电流, <0 = 未知 */
    float  yaw_rate_rps; /* 陀螺 Z */
    float  roll_rad;
    bool   imu_ok;
    float  imu_age_s;    /* 数据龄期, <0 = 未知 */
} CmdMotionFeedback_t;

/* 初始化 (幂等); 不启动任何任务 */
void cmd_motion_control_init(void);

/* 入口 1: 指令下发. 由 uart_control_parse 未来调用 */
void cmd_motion_control_submit(const CmdMotionInput_t *in);

/* 入口 2: 周期推进. 由 motor 周期任务未来调用
 *   cur_dir       -1/0/+1, 0 = 未知 (预留编码器/IMU)
 *   cur_speed_mps >=0 有效, <0 未知
 * 返回 false: 未初始化或入参非法, out 保持原值 */
bool cmd_motion_control_update(float dt_s,
                               int8_t cur_dir,
                               float cur_speed_mps,
                               CmdMotionOut_t *out);

/* 入口 3: 闭环推进 (轮速 + IMU + 电流)
 *   速度环 PI 与 ABS 互斥: ABS_BRAKING/TIMEOUT 时旁路 PI, 其余直通时 PI 接管
 *   稳定层 trim 叠加到转向, 堵转时输出归零并置 fault */
bool cmd_motion_control_update_fb(const CmdMotionFeedback_t *fb,
                                  float dt_s,
                                  CmdMotionOut_t *out);

/* 清空目标并复位状态机 (急停/重连时用) */
void cmd_motion_control_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* CMD_MOTION_CONTROL_H */

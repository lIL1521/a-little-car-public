#ifndef __FP_CALC_H
#define __FP_CALC_H

#include <stdbool.h>
#include <stdint.h>
#include <math.h>

#include "open_calc.h"   /* 传感器/计算/控制链路总开关 */

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * FPU 计算模块 (fp_calc) — 裸机/FreeRTOS 双兼容, 不依赖调度环境
 *
 * 范围: 仅计算模块不挂 FreeRTOS (AGENTS.md 阶段一确认)
 * 输入: g_spi_sensor (SPI 拆解全局, volatile 读) + g_uart_move (UART 控制)
 * 输出: FpCalcOut_t (全局, 供 PWM/电机任务消费)
 * 节拍: 由调用方决定 (TIM6/7 ISR 置标志 → 主循环调 fp_update)
 *
 * 全部 float 运算 (M4F FPU 仅单精度; double 会掉软浮点库)
 * ================================================================ */

/* 缺失的输入变量: 需上游补充 (详单见 memory_save) */
#define FP_PI 3.14159265358979f

/* 计算模块总开关: 由 open_calc.h 的 OPEN_CALC_FP 决定 (0=禁用, 1=启用)
 * 改用纯计算模块 (attitude/pid/geo/motion) 后, 本文件只负责读全局/写全局。 */
#ifndef FP_CALC_ENABLE
#define FP_CALC_ENABLE OPEN_CALC_FP
#endif

/* ── 输出结构体: 全部单精度, packed 贴合线上布局 ── */
typedef struct __attribute__((packed)) {
    /* 姿态角 (由 orientation[4] quat 换算, 单位: 弧度) */
    float roll;       /* 翻滚角 */
    float pitch;      /* 俯仰角 */
    float yaw;        /* 偏航角 */
    float yaw_rate;   /* 偏航角速度 (由 gyro[2] 原始值) */

    /* PID 输出 (电机占空比/功率百分比 0..1) */
    float pid_roll;   /* 滚转通道 PID 输出 */
    float pid_pitch;  /* 俯仰通道 PID 输出 */
    float pid_yaw;    /* 偏航通道 PID 输出 */

    /* GPS 导航 (浮点近似, 单位: 米) */
    float gps_alt_m;      /* 海拔 (float 近似, 由 double altitude) */
    float gps_hdop;       /* 水平精度因子: 缺失输入, 暂为 0 */
    float gps_speed_mps;  /* 地面速度: 缺失输入, 暂为 0 */

    /* 融合滤波结果 (Mahony 输出, 与输入 quat 同级) */
    float fusion_quat[4]; /* 融合后四元数 (x,y,z,w) */

    /* 电机混控输出 (fp_motor_mix 产出, 供 motor 模块消费) */
    float motor_l;    /* 左电机占空比 -1..1 (符号=方向) */
    float motor_r;    /* 右电机占空比 -1..1 (符号=方向) */

    /* 状态 */
    uint32_t frame_seq;   /* 处理帧计数 (自增) */
} FpCalcOut_t;

extern volatile FpCalcOut_t g_fp_out;

/* ── 四类计算函数 (纯函数, 无 FreeRTOS 依赖) ── */
void fp_update(void);            /* 主入口: 依次执行全部计算 */

/* ① 姿态角换算 */
void fp_quat_to_euler(void);

/* ② PID 控制量 (需要 PID 增益: 当前缺失, 用常量占位) */
void fp_pid_step(void);

/* ③ GPS 导航 (float 近似 Haversine; 需目标经纬度: 缺失, 用常量占位) */
void fp_haversine_float(void);

/* ④ 自定义融合滤波 (Mahony 单步; 需 采样周期dt: 缺失, 用常量占位) */
void fp_mahony_step(void);

/* ⑤ 电机混控: g_uart_move(speed/steering) + PID → 左右电机占空比 -1..1
 * 差速混控: base=speed, turn=pid_yaw(暂); L=base-turn, R=base+turn, 限幅 [-1,1] */
void fp_motor_mix(void);

/* ── FreeRTOS 包裹层: 单任务周期调用 fp_update() (静态栈, 不占 heap)
 * 仅做调用包裹, 不改动任何 OPEN_* 开关。
 * OPEN_CTRL_MAIN=1 时 mctl 任务已在 10ms 内调用 fp_update(), 本包裹自动让位。 */
#ifndef FP_TASK_PERIOD_MS
#define FP_TASK_PERIOD_MS 10     /* 100Hz, 与 OPEN_CTRL_PERIOD_MS 同频 */
#endif
#ifndef FP_TASK_STACK
#define FP_TASK_STACK 256        /* words = 1KB: 纯计算无 printf */
#endif
#ifndef FP_TASK_PRIO
#define FP_TASK_PRIO 1
#endif

bool fp_task_start(void);        /* false = 已由 mctl 接管 或 创建失败 */
void fp_task_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* __FP_CALC_H */

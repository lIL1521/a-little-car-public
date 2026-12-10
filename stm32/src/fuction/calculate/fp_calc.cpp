/*
 * FPU 计算模块实现 (fp_calc.cpp)
 * - 仅计算, 不含任何调度 (调用方负责节拍: TIM6/7 ISR 置标志 → 主循环 fp_update)
 * - 全部 float 运算 (M4F FPU 仅单精度)
 * - 使用现有全局: g_spi_sensor (SPI 拆解) / g_uart_move (UART 控制)
 * - 缺失输入以 #define 常量占位, 上游补充后替换
 */
#include "calc/fp_calc.h"
#include "open_calc.h"
#include "spi.h"
#include "io.h"
#include "calc/attitude_calc.h"
#include "calc/pid_calc.h"
#include "calc/motion_calc.h"
#include "calc/geo_calc.h"
#include <math.h>
#include <string.h>
#include <Arduino.h>
#include "swo.h"

/* ── 缺失输入占位常量 (清单见记忆) ── */
#ifndef FP_MAHONY_DT
#define FP_MAHONY_DT  0.01f   /* 采样周期: 缺失, 占位 100Hz */
#endif
#ifndef FP_MAHONY_KP
#define FP_MAHONY_KP  2.0f    /* 比例增益: 缺失 */
#endif
#ifndef FP_MAHONY_KI
#define FP_MAHONY_KI  0.0f    /* 积分增益: 缺失 */
#endif

/* PID 增益: 缺失输入, 常量占位 */
#ifndef FP_PID_KP
#define FP_PID_KP  1.0f
#endif
#ifndef FP_PID_KI
#define FP_PID_KI  0.0f
#endif
#ifndef FP_PID_KD
#define FP_PID_KD  0.0f
#endif

/* GPS 目标点: 缺失输入, 常量占位 (需上游提供) */
#ifndef FP_GPS_TARGET_LAT
#define FP_GPS_TARGET_LAT  0.0f
#endif
#ifndef FP_GPS_TARGET_LON
#define FP_GPS_TARGET_LON  0.0f
#endif

/* ── 输出全局 ── */
volatile FpCalcOut_t g_fp_out;

/* ── 内部状态 (纯计算模块实例) ── */
static PidCalcState_t s_pid[3];
static bool s_pid_ready = false;
static AttitudeMahonyState_t s_mahony;
static bool s_mahony_ready = false;

/* ═══ ① 姿态角换算: quat(x,y,z,w) → roll/pitch/yaw (弧度) ═══ */
void fp_quat_to_euler(void)
{
    float q[4];
    float roll = 0.0f;
    float pitch = 0.0f;
    float yaw = 0.0f;

    /* packed 结构体成员不能取地址, 先复制到局部 */
    q[0] = g_spi_sensor.orientation[0];
    q[1] = g_spi_sensor.orientation[1];
    q[2] = g_spi_sensor.orientation[2];
    q[3] = g_spi_sensor.orientation[3];

    if (attitude_quat_to_euler(q, &roll, &pitch, &yaw))
    {
        g_fp_out.roll  = roll;
        g_fp_out.pitch = pitch;
        g_fp_out.yaw   = yaw;
    }
    else
    {
        g_fp_out.roll  = 0.0f;
        g_fp_out.pitch = 0.0f;
        g_fp_out.yaw   = 0.0f;
    }

    g_fp_out.yaw_rate = g_spi_sensor.gyro[2];  /* 原始 gyro.z */
}

/* ═══ ② PID: 以欧拉角为目标输入, 输出电机控制量 (占位增益) ═══ */
void fp_pid_step(void)
{
    if (!s_pid_ready)
    {
        PidCalcConfig_t cfg;

        cfg.kp = FP_PID_KP;
        cfg.ki = FP_PID_KI;
        cfg.kd = FP_PID_KD;
        /* 保留原实现的“不额外限幅”语义 */
        cfg.out_min = -1.0e9f;
        cfg.out_max =  1.0e9f;
        cfg.integral_limit = 1.0e9f;
        cfg.deriv_lpf_alpha = 0.0f;

        for (int i = 0; i < 3; i++)
            pid_calc_init(&s_pid[i], &cfg);

        s_pid_ready = true;
    }

    /* 目标值: 缺失输入, 占位为 0 */
    const float target[3] = { 0.0f, 0.0f, 0.0f };
    const float meas[3]   = { g_fp_out.roll, g_fp_out.pitch, g_fp_out.yaw };
    float u[3];

    for (int i = 0; i < 3; i++)
    {
        bool ok = false;
        /* 原实现按“每帧”积分/差分, 这里 dt=1 保持等价离散语义 */
        u[i] = pid_calc_step(&s_pid[i], target[i], meas[i], 1.0f, &ok);
        if (!ok)
            u[i] = 0.0f;
    }

    g_fp_out.pid_roll  = u[0];
    g_fp_out.pid_pitch = u[1];
    g_fp_out.pid_yaw   = u[2];
}

/* ═══ ③ GPS: float 近似 Haversine (1e-7°≈1cm 够用), 距离/方位 ═══ */
void fp_haversine_float(void)
{
    GeoCalcResult_t geo;

    /* 距离/方位目前无输出字段, 结果先计算并丢弃, 待上游定义后接线 */
    (void)geo_haversine((float)g_spi_sensor.latitude,
                        (float)g_spi_sensor.longitude,
                        FP_GPS_TARGET_LAT,
                        FP_GPS_TARGET_LON,
                        &geo);

    g_fp_out.gps_alt_m     = (float)g_spi_sensor.altitude;  /* double→float 近似 */
    g_fp_out.gps_hdop      = 0.0f;   /* 缺失输入, 暂为 0 */
    g_fp_out.gps_speed_mps = 0.0f;   /* 缺失输入, 暂为 0 */
}

/* ═══ ④ Mahony 单步: gyro+accel 融合 (占位增益/采样周期) ═══ */
void fp_mahony_step(void)
{
    float gyro[3];
    float accel[3];

    if (!s_mahony_ready)
    {
        /* 纯模块从单位四元数开始; 原先 g_fp_out.fusion_quat 全零会永久卡死 */
        attitude_mahony_init(&s_mahony, FP_MAHONY_KP, FP_MAHONY_KI);
        s_mahony_ready = true;
    }

    gyro[0]  = g_spi_sensor.gyro[0];
    gyro[1]  = g_spi_sensor.gyro[1];
    gyro[2]  = g_spi_sensor.gyro[2];
    accel[0] = g_spi_sensor.accel[0];
    accel[1] = g_spi_sensor.accel[1];
    accel[2] = g_spi_sensor.accel[2];

    if (attitude_mahony_step(&s_mahony, gyro, accel, FP_MAHONY_DT))
    {
        g_fp_out.fusion_quat[0] = s_mahony.q[0];
        g_fp_out.fusion_quat[1] = s_mahony.q[1];
        g_fp_out.fusion_quat[2] = s_mahony.q[2];
        g_fp_out.fusion_quat[3] = s_mahony.q[3];
    }
}

/* ═══ ⑤ 电机混控: speed(油门) + pid_yaw(转向) → 左右电机占空比 -1..1 ═══ */
void fp_motor_mix(void)
{
    /* ponytail: g_uart_move.speed 语义未定 (m/s 或 -1..1), 先按 -1..1 占位,
       上游定标后在此加换算; 转向暂用 pid_yaw, 无 PID 数据时为 0 = 纯油门直行 */
    float l = 0.0f;
    float r = 0.0f;

    (void)motion_mix_differential(g_uart_move.speed, g_fp_out.pid_yaw, &l, &r);

    g_fp_out.motor_l = l;
    g_fp_out.motor_r = r;
}

/* ═══ 主入口: 顺序执行四类计算 (单核单 FPU, 严格串行) ═══ */
void fp_update(void)
{
#if FP_CALC_ENABLE
#if OPEN_CALC_QUAT_EULER
    fp_quat_to_euler();
#endif
#if OPEN_CALC_PID
    fp_pid_step();
#endif
#if OPEN_CALC_GPS
    fp_haversine_float();
#endif
#if OPEN_CALC_MAHONY
    fp_mahony_step();
#endif
#if OPEN_CALC_FP_MIX
    fp_motor_mix();   /* 旧混控: 主链路接管时必须关, 否则与 motorcontrol 双驱动 */
#endif
#endif
    g_fp_out.frame_seq++;
}

/* ═══ FreeRTOS 包裹层: 纯计算挂到单一周期任务, 内部逻辑一概不改 ═══ */
#if OPEN_CTRL_MAIN

/* 主链路的 mctl 任务已在自己的 10ms 循环里调用 fp_update(), 不再重复开工 */
bool fp_task_start(void) { return false; }
void fp_task_stop(void) {}

#else

#include "FreeRTOS.h"
#include "task.h"

static StackType_t  s_fp_stack[FP_TASK_STACK];
static StaticTask_t s_fp_tcb;
static TaskHandle_t s_fp_task = NULL;

static void fp_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();

    for (;;)
    {
        xTaskDelayUntil(&last, pdMS_TO_TICKS(FP_TASK_PERIOD_MS));
        fp_update();
    }
}

bool fp_task_start(void)
{
    if (s_fp_task != NULL)
        return true;

    s_fp_task = xTaskCreateStatic(fp_task, "fp_calc", FP_TASK_STACK, NULL,
                                  FP_TASK_PRIO, s_fp_stack, &s_fp_tcb);
    return s_fp_task != NULL;
}

void fp_task_stop(void)
{
    if (s_fp_task != NULL)
    {
        vTaskDelete(s_fp_task);
        s_fp_task = NULL;
    }
}

#endif /* OPEN_CTRL_MAIN */

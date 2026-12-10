/*
 * motorcontrol — 正式电机控制链路 (OPEN_CTRL_MAIN=1 才参与编译)
 *
 *    CMD_MOVE ──(uart_control.cpp)──> cmd_motion_control_submit
 *                                          │
 *     本任务 10ms: fp_update → ABS/稳定/差速 → duty_l / duty_r
 *                                          │
 *              motorA_set(左后)  motorB_set(右后)  motorC_set(齿条转向)
 *
 * - 单任务 + 静态栈: 不消耗 configTOTAL_HEAP_SIZE(24KB), 无队列 (指令走全局)
 * - 传感器宏开了但运行期数据无效 → 输出 0, 不带着坏数据驱动电机
 */
#include "open_calc.h"

#if OPEN_CTRL_MAIN

#include "motorcontrol.h"
#include "motorA.h"
#include "motorB.h"
#include "../motion/cmd_motion_control.h"
#include "calc/fp_calc.h"
#include "io.h"
#include "spi.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx_hal.h"
#include <math.h>

#if OPEN_MOTOR_C
#include "motorC.h"
#endif
#if OPEN_CALC_USES_ENCODER
#include "calc/wheel_speed_calc.h"
#endif
#if OPEN_SENSOR_CURRENT
#include "../../sensors/power/INA226.h"
#endif

#if OPEN_CTRL_LOG
#include <stdio.h>
#define MC_LOGI(...) printf("[MCTL] " __VA_ARGS__)
#else
#define MC_LOGI(...) ((void)0)
#endif

/* ── 任务静态资源 ── */
static StackType_t  s_mc_stack[OPEN_CTRL_TASK_STACK];
static StaticTask_t s_mc_tcb;
static TaskHandle_t s_mc_task = NULL;
static bool         s_mc_ready = false;

/* ═══════ 传感器有效性 (只对"被计算使用"的数据做检查) ═══════ */
#if OPEN_CALC_USES_IMU
static uint32_t s_imu_tick   = 0;
static uint8_t  s_imu_marker = 0;

/* SPI 每帧刷新 marker_imu; 值不变说明帧停了 (不用 float 比较) */
static void mc_imu_poll(void)
{
    const uint8_t m = g_spi_sensor.marker_imu;
    if (m != s_imu_marker)
    {
        s_imu_marker = m;
        s_imu_tick   = HAL_GetTick();
    }
}

static bool mc_imu_fresh(void)
{
    return (HAL_GetTick() - s_imu_tick) <= OPEN_SENSOR_IMU_MAX_AGE_MS;
}

static float mc_imu_age_s(void)
{
    return (float)(HAL_GetTick() - s_imu_tick) / 1000.0f;
}
#endif

#if OPEN_CALC_USES_ENCODER
/* ponytail: 编码器驱动尚未实现 (全仓无 TIM 输入捕获代码)。这里是唯一接线点:
 * 填好真实计数增量来源后, 轮速/速度环才会真的工作。
 * 驱动落地前恒返回 false → 主链路判传感器失效 → 不下发 (duty=0)。 */
static bool mc_encoder_read(int32_t *count_l, int32_t *count_r)
{
    (void)count_l;
    (void)count_r;
    return false;
}

static WheelSpeedState_t s_ws_l;
static WheelSpeedState_t s_ws_r;
static bool    s_ws_ready = false;
static int32_t s_enc_prev_l = 0;
static int32_t s_enc_prev_r = 0;
#endif

#if OPEN_SENSOR_CURRENT
static bool s_ina_ready = false;
#endif

#if OPEN_CALC_USES_CURRENT
/* 读母线电流; 失败返回 NAN → 调用方按传感器失效处理 */
static float mc_current_read(void)
{
    float a = NAN;

    if (!s_ina_ready)
        return NAN;
    if (!INA226_GetCurrent(&a))
        return NAN;
    return a;
}
#endif

/* ═══════ 反馈组装 (仅启用速度环时用) ═══════ */
#if OPEN_CALC_USES_ENCODER
static bool mc_feedback(CmdMotionFeedback_t *fb, float dt_s)
{
    int32_t cl = 0;
    int32_t cr = 0;
    float   vl = 0.0f;
    float   vr = 0.0f;

    if (!s_ws_ready)
    {
        wheel_speed_init(&s_ws_l, NULL);   /* 默认 cpr/减速比/周长, 实测后覆盖 */
        wheel_speed_init(&s_ws_r, NULL);
        s_ws_ready = true;
    }

    if (!mc_encoder_read(&cl, &cr))
        return false;                       /* 驱动缺失 → 失效 */

    if (!wheel_speed_update(&s_ws_l, cl - s_enc_prev_l, dt_s, &vl))
        return false;
    if (!wheel_speed_update(&s_ws_r, cr - s_enc_prev_r, dt_s, &vr))
        return false;
    s_enc_prev_l = cl;
    s_enc_prev_r = cr;

    fb->v_left_mps  = vl;
    fb->v_right_mps = vr;
    fb->cur_dir     = 0;                    /* 0 = 由轮速符号推断 */

#if OPEN_CALC_USES_CURRENT
    fb->current_a = mc_current_read();      /* NAN = 失效 */
#else
    fb->current_a = -1.0f;                  /* <0 = 未知, 堵转守卫不触发 */
#endif

#if OPEN_CALC_USES_IMU
#if OPEN_CALC_FP && OPEN_CALC_QUAT_EULER
    /* 姿态已在 g_fp_out (fp_update 已在本任务前执行) */
    fb->yaw_rate_rps = g_fp_out.yaw_rate;
    fb->roll_rad     = g_fp_out.roll;
#else
    /* 没启用姿态换算: 直接用原始 gyro, roll 不可得 */
    fb->yaw_rate_rps = g_spi_sensor.gyro[2];
    fb->roll_rad     = 0.0f;
#endif
    fb->imu_ok       = mc_imu_fresh();
    fb->imu_age_s    = mc_imu_age_s();
#else
    fb->yaw_rate_rps = 0.0f;
    fb->roll_rad     = 0.0f;
    fb->imu_ok       = false;
    fb->imu_age_s    = -1.0f;
#endif
    return true;
}
#endif /* OPEN_CALC_USES_ENCODER */

/* ═══════ 输出 ═══════ */
static void mc_apply(float duty_l, float duty_r, float duty_s)
{
#if OPEN_MOTOR_A
    motorA_set(duty_l);
#endif
#if OPEN_MOTOR_B
    motorB_set(duty_r);
#endif
#if OPEN_MOTOR_C
    motorC_set(duty_s);
#else
    (void)duty_s;
#endif

    /* 镜像给遥测/USB MSC 日志, 主链路关闭旧混控后此处是唯一写入者 */
    g_fp_out.motor_l = duty_l;
    g_fp_out.motor_r = duty_r;
}

/* 齿条转向: steering 直通 + 死区 (符号=方向) */
static float mc_steer_duty(void)
{
    float st = g_uart_move.steering;

    if (!isfinite(st))
        return 0.0f;
    if (st > 1.0f)  st = 1.0f;
    if (st < -1.0f) st = -1.0f;
    if (st <= OPEN_CTRL_STEER_DEADBAND && st >= -OPEN_CTRL_STEER_DEADBAND)
        return 0.0f;

    return st * OPEN_CTRL_STEER_GAIN;
}

static void mc_step(float dt_s)
{
    CmdMotionOut_t out;
    float dl = 0.0f;
    float dr = 0.0f;
    bool  ok = false;

    /* 保护 1: UART 链路断开 (3s 无任何上行字节, 心跳也不来) → 输出 0
     * 保护 2: 上位机松手后不再发 CMD_MOVE (日志实测: 最后一帧 y=0.34 后
     *         只剩心跳, 不会补发 y=0) → 超过 OPEN_CTRL_CMD_TIMEOUT_MS 归零。
     * ponytail: 两条都要 —— 只看链路会"松手不停车", 只看指令超时则阈值必须
     *           大于实测帧间隔 (≤400ms), 否则按住不动会被误判成顿挫。 */
    if (Uart_Connected_Flag == 0 ||
        (HAL_GetTick() - g_last_move_cmd_tick) > OPEN_CTRL_CMD_TIMEOUT_MS)
    {
        mc_apply(0.0f, 0.0f, 0.0f);
        return;
    }

    /* 被计算使用的传感器必须先自证有效, 否则一律不下发;
     * 仅接入但没参与计算的数据掉线不影响控制 */
#if OPEN_CALC_USES_IMU
    if (!mc_imu_fresh())
    {
        mc_apply(0.0f, 0.0f, 0.0f);
        return;
    }
#endif

#if OPEN_CALC_USES_ENCODER
    {
        CmdMotionFeedback_t fb;

        if (mc_feedback(&fb, dt_s))
            ok = cmd_motion_control_update_fb(&fb, dt_s, &out);
    }
#else
    /* 无轮速: 开环 ABS + 差速 (cur_speed_mps < 0 = 未知) */
    ok = cmd_motion_control_update(dt_s, 0, -1.0f, &out);
#endif

    if (!ok)
    {
        mc_apply(0.0f, 0.0f, 0.0f);   /* 入参非法/传感器失效 → 停 */
        return;
    }

    dl = out.duty_l;
    dr = out.duty_r;

    mc_apply(dl, dr, mc_steer_duty());
}

/* ═══════ 任务: 计算节拍 + 控制节拍同一 10ms 串行 (免额外任务/队列) ═══════ */
static void motorcontrol_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    uint32_t   prev = HAL_GetTick();

    for (;;)
    {
        xTaskDelayUntil(&last, pdMS_TO_TICKS(OPEN_CTRL_PERIOD_MS));

        const uint32_t now = HAL_GetTick();
        float dt_s = (float)(now - prev) / 1000.0f;
        prev = now;
        if (!(dt_s > 0.0f))
            dt_s = (float)OPEN_CTRL_PERIOD_MS / 1000.0f;

#if OPEN_CALC_USES_IMU
        mc_imu_poll();
#endif
#if OPEN_CALC_FP
        fp_update();
#endif

        mc_step(dt_s);
    }
}

/* ═══════ 对外接口 ═══════ */
bool motorcontrol_init(void)
{
    if (s_mc_ready)
        return true;

#if OPEN_MOTOR_A
    motorA_init();
#endif
#if OPEN_MOTOR_B
    motorB_init();
#endif
#if OPEN_MOTOR_C
    motorC_init();
#endif

#if OPEN_SENSOR_CURRENT
    /* 接入即初始化驱动; 是否注入计算由 OPEN_CALC_USES_CURRENT 决定 */
    s_ina_ready = INA226_Init();
    MC_LOGI("ina226 init=%d\n", (int)s_ina_ready);
#endif

    cmd_motion_control_init();
    s_mc_ready = true;
    MC_LOGI("init ok\n");
    return true;
}

bool motorcontrol_start(void)
{
    if (!motorcontrol_init())
        return false;
    if (s_mc_task != NULL)
        return true;

    s_mc_task = xTaskCreateStatic(motorcontrol_task, "mctl",
                                  OPEN_CTRL_TASK_STACK, NULL,
                                  OPEN_CTRL_TASK_PRIO, s_mc_stack, &s_mc_tcb);
    if (s_mc_task == NULL)
    {
        MC_LOGI("task create FAILED\n");
        return false;
    }
    return true;
}

void motorcontrol_stop(void)
{
    mc_apply(0.0f, 0.0f, 0.0f);
#if OPEN_MOTOR_C
    motorC_stop();
#endif
    cmd_motion_control_reset();

    if (s_mc_task != NULL)
    {
        vTaskDelete(s_mc_task);
        s_mc_task = NULL;
    }
}

#else /* !OPEN_CTRL_MAIN */

/* 主链路关闭: 本文件不产生任何代码 (避免空编译单元) */
typedef int motorcontrol_unused_t;

#endif /* OPEN_CTRL_MAIN */

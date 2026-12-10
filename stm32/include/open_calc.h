#ifndef OPEN_CALC_H
#define OPEN_CALC_H

/*
 * open_calc.h — 传感器接入 / 计算启用 / 控制链路切换 总开关
 *
 * 约定:
 *  - 1 = 启用, 0 = 关闭; 关闭的代码在编译期剔除 (不占 Flash/RAM)
 *  - 全部用 #ifndef 包裹, 可用 build_flags -DXXX=n 临时覆盖, 不必改本文件
 *  - 传感器宏 = "该硬件是否已接"。宏开但运行期数据无效 → 主链路不下发 (duty=0),
 *    绝不带着坏数据驱动电机 (电机的接线宏同理, 见 §④)
 *  - 计算宏只控制"调用点"是否执行; include/calc/ 下纯 C 算法模块始终编译
 *    (无副作用, 便于 `pio test -e native` 回归)
 */

/* ═══════════════════════════════════════════════════════════════════
 * ① 传感器接入
 * ═══════════════════════════════════════════════════════════════════ */
#ifndef OPEN_SENSOR_IMU
#define OPEN_SENSOR_IMU 1              /* SPI 帧: accel/gyro/orientation (g_spi_sensor) */
#endif
#ifndef OPEN_SENSOR_GPS
#define OPEN_SENSOR_GPS 0              /* SPI 帧: latitude/longitude/altitude */
#endif
#ifndef OPEN_SENSOR_ENCODER
#define OPEN_SENSOR_ENCODER 0          /* 后二轮编码器计数: 驱动未实现 (见 motorcontrol.c) */
#endif
#ifndef OPEN_SENSOR_CURRENT
#define OPEN_SENSOR_CURRENT 0          /* INA226 母线电流: 驱动已移植, 未调用 */
#endif
#ifndef OPEN_SENSOR_ADC_MOTOR
#define OPEN_SENSOR_ADC_MOTOR 0        /* PC4/ADC1_IN14 备用测量口 (motor_adc_read) */
#endif
#ifndef OPEN_SENSOR_ADC_POWER
#define OPEN_SENSOR_ADC_POWER 0        /* PC4/ADC1_IN14 驱动电流检测: 已关闭(读数不稳定), PC4 释放 */
#endif
#ifndef OPEN_SENSOR_HALL
#define OPEN_SENSOR_HALL 1             /* PD10/PD11 霍尔方波输入 (EXTI 上升沿) */
#endif

/* 运行期有效窗口: 超时即判失效 → 不下发 */
#ifndef OPEN_SENSOR_IMU_MAX_AGE_MS
#define OPEN_SENSOR_IMU_MAX_AGE_MS 200u
#endif

/* ═══════════════════════════════════════════════════════════════════
 * ② 控制链路切换 (互斥, 编译期校验在文件末尾)
 * ═══════════════════════════════════════════════════════════════════ */
#ifndef OPEN_CTRL_MAIN
#define OPEN_CTRL_MAIN 1               /* 正式链路: CMD_MOVE → cmd_motion_control → A/B/C */
#endif
#ifndef OPEN_CTRL_OPENLOOP
#define OPEN_CTRL_OPENLOOP 0           /* 副级开环: CMD_MOVE → motor_test → motorA(speed_y) */
#endif

/* 主链路任务参数 (静态栈, 不占 configTOTAL_HEAP_SIZE 的 24KB) */
#ifndef OPEN_CTRL_PERIOD_MS
#define OPEN_CTRL_PERIOD_MS 10         /* 控制/计算节拍 10ms = 100Hz (与 FP_MAHONY_DT 一致) */
#endif
#ifndef OPEN_CTRL_CMD_TIMEOUT_MS
#define OPEN_CTRL_CMD_TIMEOUT_MS 1000  /* CMD_MOVE 停发 → 输出 0 (松手保护)
                                        * 实测按住时 3-5Hz (帧间隔 ≤400ms), 留 2.5 倍
                                        * 余量; 不要降到 500ms: 会误判成周期性
                                        * 归零 → 电机顿挫 */
#endif
#ifndef OPEN_CTRL_TASK_STACK
#define OPEN_CTRL_TASK_STACK 512       /* words (2KB): 纯 float 运算, 无 printf */
#endif
#ifndef OPEN_CTRL_TASK_PRIO
#define OPEN_CTRL_TASK_PRIO 3          /* 高于 uart_ctrl(1)/spi(1), 低于 timer(3) 同级 */
#endif
#ifndef OPEN_CTRL_LOG
#define OPEN_CTRL_LOG 0                /* 1 = 主链路 printf 诊断 (调试 UART, 需加大栈) */
#endif

/* 齿条转向 (motorC) 指令整形 */
#ifndef OPEN_CTRL_STEER_DEADBAND
#define OPEN_CTRL_STEER_DEADBAND 0.05f /* |steering| 小于此值 → 0, 防齿条抖动 */
#endif
#ifndef OPEN_CTRL_STEER_GAIN
#define OPEN_CTRL_STEER_GAIN 1.0f      /* steering → motorC 占空比 (待实测标定) */
#endif

/* ═══════════════════════════════════════════════════════════════════
 * ③ 计算功能 (与 §① 传感器接入完全解耦)
 *
 * - 本区每个宏 = "这段计算是否执行", 取值与传感器是否接入无关
 * - 传感器接了 ≠ 参与计算: SENSOR=1 而所有依赖它的 CALC 都是 0 → 该路数据
 *   不进控制回路, 也不会因它失效而停机 (见 §④ OPEN_CALC_USES_*)
 * - 反过来 CALC=1 而没有数据源 → 编译期 #error (见 §⑥), 不会拿零值/陈旧值算
 * - OPEN_CALC_FP=0 时本区子项全部不执行 (父开关)
 * ═══════════════════════════════════════════════════════════════════ */
#ifndef OPEN_CALC_FP
#define OPEN_CALC_FP 1                 /* fp_calc.cpp 总开关 = 是否被 10ms 任务调用 */
#endif
#ifndef OPEN_CALC_QUAT_EULER
#define OPEN_CALC_QUAT_EULER 1         /* [需 IMU] 四元数 → roll/pitch/yaw */
#endif
#ifndef OPEN_CALC_MAHONY
#define OPEN_CALC_MAHONY 0             /* [需 IMU] gyro+accel 融合 → fusion_quat */
#endif
#ifndef OPEN_CALC_GPS
#define OPEN_CALC_GPS 0                /* [需 GPS] 纬度/经度/海拔 → gps_* */
#endif
#ifndef OPEN_CALC_PID
#define OPEN_CALC_PID 0                /* [需 IMU] 姿态 PID: 目标值仍是占位 0, 无消费者 */
#endif
#ifndef OPEN_CALC_FP_MIX
#define OPEN_CALC_FP_MIX 0             /* [需 UART+IMU] 旧混控写 g_fp_out.motor_l/r;
                                        * 主链路接管时必须关, 否则双驱动 */
#endif
#ifndef OPEN_CALC_ABS
#define OPEN_CALC_ABS 0                /* [需 UART] ABS 点刹 (生效于 cmd_motion_control.c) */
#endif
#ifndef OPEN_CALC_STABILITY
#define OPEN_CALC_STABILITY 0          /* [需 IMU+编码器] 稳定层 trim;
                                        * 仅闭环有动作影响, 闭环接入后再开 */
#endif
#ifndef OPEN_CALC_SPEED_PI
#define OPEN_CALC_SPEED_PI 0           /* [需编码器] 速度环 PI (闭环唯一入口) */
#endif
#ifndef OPEN_CALC_WHEEL_SPEED
#define OPEN_CALC_WHEEL_SPEED 0        /* [需编码器] 计数 → 线速度 (卡尔曼) */
#endif
/* 说明: battery_calc / vehicle_model / csv_replay 目前无任何调用点, 不设开关
 * (设了也不会改变行为)。接入时再补对应宏。 */

/* ═══════════════════════════════════════════════════════════════════
 * ④ 数据依赖汇总 (自动推导, 不要手改)
 *
 * OPEN_CALC_USES_X=1 表示"有已启用的计算真的在读 X 这路数据"。
 * 运行期只有 USES=1 的数据失效才触发安全停机; 仅仅 SENSOR=1 (接入)
 * 而 USES=0 时, 该路数据掉线不影响车辆控制。
 * ═══════════════════════════════════════════════════════════════════ */
#define OPEN_CALC_USES_ENCODER \
    (OPEN_SENSOR_ENCODER && (OPEN_CALC_WHEEL_SPEED || OPEN_CALC_SPEED_PI))

#define OPEN_CALC_USES_IMU \
    ((OPEN_CALC_FP && (OPEN_CALC_QUAT_EULER || OPEN_CALC_MAHONY || OPEN_CALC_PID)) || \
     (OPEN_CALC_STABILITY && OPEN_CALC_USES_ENCODER))

#define OPEN_CALC_USES_GPS   (OPEN_CALC_FP && OPEN_CALC_GPS)

/* 电流只被堵转守卫消费, 而堵转在速度环内 → 跟闭环绑定 */
#define OPEN_CALC_USES_CURRENT \
    (OPEN_SENSOR_CURRENT && OPEN_CALC_USES_ENCODER && OPEN_CALC_SPEED_PI)

/* ═══════════════════════════════════════════════════════════════════
 * ⑤ 执行机构接入 (电机接线是否已接)
 * ═══════════════════════════════════════════════════════════════════ */
#ifndef OPEN_MOTOR_A
#define OPEN_MOTOR_A 1                 /* 左后轮: PD14=PWM(TIM4_CH3), PD12=方向 */
#endif
#ifndef OPEN_MOTOR_B
#define OPEN_MOTOR_B 0                 /* 右后轮: PD15=PWM(TIM4_CH4), PD13=方向 */
#endif
#ifndef OPEN_MOTOR_C
#define OPEN_MOTOR_C 0                 /* 前齿条转向: 引脚未确认, 暂不启用 */
#endif

/* ── motorC 引脚 (OPEN_MOTOR_C=1 前必须先填好下面 7 项, 并把 PINS_SET 置 1) ──
 * 参考 (TIM5_CH1 = PA0, 通用定时器, 无需 MOE):
 *   OPEN_MOTOR_C_PWM_TIM     TIM5
 *   OPEN_MOTOR_C_TIM_CLK_EN  __HAL_RCC_TIM5_CLK_ENABLE
 *   OPEN_MOTOR_C_PWM_AF      GPIO_AF2_TIM5
 *   OPEN_MOTOR_C_PWM_PORT    GPIOA
 *   OPEN_MOTOR_C_PWM_PIN     GPIO_PIN_0
 *   OPEN_MOTOR_C_DIR_PORT    GPIOA
 *   OPEN_MOTOR_C_DIR_PIN     GPIO_PIN_1
 * 若改用 TIM1/TIM8 等高级定时器, 还需把 OPEN_MOTOR_C_TIM_ADVANCED 置 1 (补 MOE)。
 */
#ifndef OPEN_MOTOR_C_PINS_SET
#define OPEN_MOTOR_C_PINS_SET 0
#endif
#ifndef OPEN_MOTOR_C_TIM_ADVANCED
#define OPEN_MOTOR_C_TIM_ADVANCED 0
#endif
#ifndef OPEN_MOTOR_C_PWM_TIM
#define OPEN_MOTOR_C_PWM_TIM TIM5
#endif
#ifndef OPEN_MOTOR_C_PWM_CHANNEL
#define OPEN_MOTOR_C_PWM_CHANNEL TIM_CHANNEL_1
#endif
#ifndef OPEN_MOTOR_C_TIM_CLK_EN
#define OPEN_MOTOR_C_TIM_CLK_EN __HAL_RCC_TIM5_CLK_ENABLE
#endif
#ifndef OPEN_MOTOR_C_GPIO_CLK_EN
#define OPEN_MOTOR_C_GPIO_CLK_EN __HAL_RCC_GPIOA_CLK_ENABLE /* PWM/方向同端口; 跨端口时改成 do{...}while(0) */
#endif
#ifndef OPEN_MOTOR_C_PWM_AF
#define OPEN_MOTOR_C_PWM_AF GPIO_AF2_TIM5
#endif
#ifndef OPEN_MOTOR_C_PWM_PORT
#define OPEN_MOTOR_C_PWM_PORT GPIOA
#endif
#ifndef OPEN_MOTOR_C_PWM_PIN
#define OPEN_MOTOR_C_PWM_PIN GPIO_PIN_0
#endif
#ifndef OPEN_MOTOR_C_DIR_PORT
#define OPEN_MOTOR_C_DIR_PORT GPIOA
#endif
#ifndef OPEN_MOTOR_C_DIR_PIN
#define OPEN_MOTOR_C_DIR_PIN GPIO_PIN_1
#endif
#ifndef OPEN_MOTOR_C_PWM_PERIOD
#define OPEN_MOTOR_C_PWM_PERIOD 1000   /* ARR+1, 与 motor_common 的 MOTOR_PWM_PERIOD 一致 */
#endif
#ifndef OPEN_MOTOR_C_PWM_PSC
#define OPEN_MOTOR_C_PWM_PSC 4         /* 84MHz/4/1000 = 21kHz */
#endif

/* ═══════════════════════════════════════════════════════════════════
 * ⑥ 编译期互斥 / 数据源一致性校验
 * ═══════════════════════════════════════════════════════════════════ */
#if OPEN_CTRL_MAIN && OPEN_CTRL_OPENLOOP
#error "OPEN_CTRL_MAIN 与 OPEN_CTRL_OPENLOOP 只能二选一 (同时开会双驱动电机)"
#endif

/* 开环链路的唯一执行器是 motorA: 关掉它开环就没有意义, 且会静默不动作 */
#if OPEN_CTRL_OPENLOOP && !OPEN_MOTOR_A
#error "OPEN_CTRL_OPENLOOP=1 需要 OPEN_MOTOR_A=1 (开环只驱动 motorA)"
#endif

#if OPEN_MOTOR_C && !OPEN_MOTOR_C_PINS_SET
#error "OPEN_MOTOR_C=1 但引脚未确认: 先在 open_calc.h 填 OPEN_MOTOR_C_* 并把 OPEN_MOTOR_C_PINS_SET 置 1"
#endif

/* PC4/ADC1_IN14 只能由一个模块负责采样 */
#if OPEN_SENSOR_ADC_POWER && OPEN_SENSOR_ADC_MOTOR
#error "PC4/ADC1_IN14 同时被 power_adc 与 motor_adc 占用, 只能开一个"
#endif

/* 计算要数据, 但数据源没接 → 拒绝编译 (否则会拿 0/陈旧值参与运算) */
#if OPEN_CALC_USES_IMU && !OPEN_SENSOR_IMU
#error "有计算在用 IMU 数据, 但 OPEN_SENSOR_IMU=0 (先接入, 或关掉相关计算)"
#endif
#if OPEN_CALC_USES_GPS && !OPEN_SENSOR_GPS
#error "OPEN_CALC_GPS=1 但 OPEN_SENSOR_GPS=0"
#endif
#if OPEN_CALC_USES_ENCODER && !OPEN_SENSOR_ENCODER
#error "速度环/轮速计算需要编码器, 但 OPEN_SENSOR_ENCODER=0"
#endif
#if OPEN_CALC_USES_CURRENT && !OPEN_SENSOR_CURRENT
#error "速度环的堵转守卫需要母线电流, 但 OPEN_SENSOR_CURRENT=0"
#endif

#endif

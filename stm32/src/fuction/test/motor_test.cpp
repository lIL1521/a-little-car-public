/*
 * motor_test (初步): 仅控制 motorA, 事件驱动
 * - 事件源: UART CMD_MOVE 解析完成 (uart_control_parse → motor_test_on_move)
 * - 映射: speed_y > 0 正转 / < 0 反转, 幅值夹到 [-1, 1] (0 = 停)
 * - 只调 motor 抽象: motorA_init (首次惰性) / motorA_set
 */
#include "motor_test.h"
#include "../control/motor/motorA.h"
#include "open_calc.h"
#include <Arduino.h>
#include <math.h>
#include "swo.h"

void motor_test_on_move(const UartMoveData_t *mv)
{
    static bool inited = false;

#if !OPEN_MOTOR_A
    /* 执行器未接入: 不动作也不打日志, 避免 [MOTOR] duty=xx 骗人 */
    (void)mv;
    (void)inited;
    return;
#endif

    if (mv == NULL)
        return;

    if (!inited) {              /* 首次事件惰性初始化电机硬件 */
        motorA_init();
        inited = true;
    }

    float duty = mv->speed_y;
    if (duty >  1.0f) duty =  1.0f;
    if (duty < -1.0f) duty = -1.0f;

    motorA_set(duty);          /* 符号=方向: >0 正转, <0 反转, 0 停 */

    /* 诊断日志: 打印实际写入的 duty/CCR/方向 (SWO 不支持 %f, ×100 整数化)
     * 判读: y 过 0.5 后此值仍单调增大 → 控制板已正确输出, 问题在驱动板/电源 */
    Log.printf("[MOTOR] y=%ld duty=%ld CCR=%u dir=%d\n",
               (long)(mv->speed_y * 100.0f),
               (long)(duty * 100.0f),
               (unsigned)(fabsf(duty) * 1000.0f),
               (duty > 0.0f) ? 1 : 0);
}

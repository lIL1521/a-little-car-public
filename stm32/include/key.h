#ifndef KEY_H
#define KEY_H

#include "led_pwm.h"

#ifdef __cplusplus
extern "C" {
#endif

void keyInit();
void keyScan();

#ifdef __cplusplus
}
#endif

#endif // KEY_H
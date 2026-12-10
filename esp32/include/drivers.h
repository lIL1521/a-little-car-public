#ifndef DRIVERS_H
#define DRIVERS_H

#include "connect.h"
#include <Wire.h>

void soc_i2c();
void hardware_detect();

//part-1 硬件检测

#define LED_PIN 2
#define LEDC_CH 0
#define LEDC_RES 8     // 8位分辨率 (0-255)
#define LEDC_FREQ 5000 // 5kHz 频率

void startBreathTask();

//part-2 pwm灯光控制

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#ifndef START_SCREEN_MODE
#define START_SCREEN_MODE 0
#endif
// 屏幕尺寸定义
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
#define SCREEN_ADDRESS 0x3C

#include <time.h>

// 3D点结构定义
struct Point2D { float x, y; };
struct Point3D { float x, y, z; };

// 声明全局显示对象，供外部使用
extern Adafruit_SSD1306 display;

// 初始化函数声明
void initDisplay();

// 3D绘制相关函数声明
void updateCubeRotation();
void drawCubeFrame();
float getCurrentFPS();
void drawSystemMonitor();

void screen_refresh();

extern bool isTimeSynced(void);

//part-3 屏幕刷新显示

#endif
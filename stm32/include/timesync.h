#ifndef __TIMESYNC_H
#define __TIMESYNC_H

#include <stdint.h>
#include <stdbool.h>
#include <FreeRTOS.h>
#include "task.h"
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include <Arduino.h>

void TimeSync_Init(uint32_t initial_timestamp);
void TimeSync_SetLocalTimestamp(uint32_t timestamp);
uint32_t TimeSync_GetLocalTimestamp(void);
void TimeSync_SaveToRtcCounter(uint32_t timestamp);

void TimeSync_OnTimeRequest(uint8_t mode);
void TimeSync_OnTimeData(uint32_t peer_timestamp);
void time_show_rtc(void);
bool TimeSync_StartShowTask(uint32_t priority, uint16_t stack_depth, uint32_t period_ms);

/* EEPROM 固定存储接口 */
void     TimeSync_SaveToStorage(void);
uint32_t TimeSync_LoadFromStorage(void);
bool     TimeSync_HasStoredTimestamp(void);
void     TimeSync_ClearStorage(void);

void MX_RTC_Init(void);
uint32_t RTC_GetUnixTimestamp(void);
void RTC_SetUnixTimestamp(uint32_t timestamp);
bool RTC_IsTimeValid(void);

#ifndef RTC_LOG
#define RTC_LOG 0
#endif

void time_sync();

#endif

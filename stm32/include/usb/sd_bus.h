#ifndef __SD_BUS_H
#define __SD_BUS_H

/**
 * @brief  SDIO 总线互斥仲裁
 * @note   固件写卡（任务上下文，经 FatFs -> MMC_disk_*）与 USB MSC 读卡
 *         （中断上下文，直接 MMC_disk_read）会共用同一个 SDIO 句柄。
 *         轮询式 HAL_SD_* 不可重入，故用一把二值信号量串行化。
 *         调用方无需区分上下文：take/give 内部用 __get_IPSR() 自动判定。
 */

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/** 创建总线信号量（须在调度器启动前调用）。 */
void sd_bus_init(void);

/** 获取总线，timeout_ms 仅任务上下文生效；中断上下文为非阻塞。返回 1 成功。 */
int  sd_bus_take(uint32_t timeout_ms);

/** 释放总线。 */
void sd_bus_give(void);

#ifdef __cplusplus
}
#endif

#endif /* __SD_BUS_H */

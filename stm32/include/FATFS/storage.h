#ifndef __STORAGE_H
#define __STORAGE_H

/**
 * @brief  存储设备驱动声明头文件
 * @note   为 FATFS diskio 胶合层提供底层存储驱动函数声明。
 *         各驱动函数由对应的存储模块（RAM/Flash、MMC/SD、USB）实现。
 *         本文件由项目提供，不修改 FATFS 库源码。
 */

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

// /*======================================================================*/
// /*  RAM / Flash 模拟盘驱动                                               */
// /*  用于内部 Flash 或 RAM Disk 存储                                      */
// /*======================================================================*/
// int RAM_disk_status(void);
// int RAM_disk_initialize(void);
// int RAM_disk_read(uint8_t *buff, uint32_t sector, unsigned int count);
// int RAM_disk_write(const uint8_t *buff, uint32_t sector, unsigned int count);
// int RAM_disk_ioctl(uint8_t cmd, void *buff);

/*======================================================================*/
/*  MMC / SD 卡驱动                                                      */
/*  用于外部 SD 卡存储（SPI 或 SDIO 接口）                                */
/*======================================================================*/
int MMC_disk_status(void);
int MMC_disk_initialize(void);
int MMC_disk_read(uint8_t *buff, uint32_t sector, unsigned int count);
int MMC_disk_write(const uint8_t *buff, uint32_t sector, unsigned int count);
int MMC_disk_ioctl(uint8_t cmd, void *buff);

// /*======================================================================*/
// /*  USB 大容量存储驱动                                                    */
// /*  用于 USB 主机模式下的 U 盘等设备                                      */
// /*======================================================================*/
// int USB_disk_status(void);
// int USB_disk_initialize(void);
// int USB_disk_read(uint8_t *buff, uint32_t sector, unsigned int count);
// int USB_disk_write(const uint8_t *buff, uint32_t sector, unsigned int count);
// int USB_disk_ioctl(uint8_t cmd, void *buff);

#ifdef __cplusplus
}
#endif

#endif /* __STORAGE_H */

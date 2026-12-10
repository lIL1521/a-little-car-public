/**
 * @file    usb_msc.c
 * @brief   Type-C USB MSC 设备端口胶合（SD 卡映射为只读可移动磁盘）
 * @note    纯 C 实现：类集成、端点 FIFO 表、存储回调。
 *          任务/日志等使用 C++ 的部分见 usb_msc_task.cpp。
 */

#include "usb_msc.h"
#include "storage.h"     /* MMC_disk_read */
#include "sdio_sd.h"     /* SD_GetCardInfo, SD_CardInfo_t */
#include "sd_bus.h"      /* SDIO 总线互斥 */
#include "sd_lock.h"     /* 会话/只读/故障状态 */

#include "usbd_core.h"
#include "usbd_msc.h"
#include "usbd_desc.h"

/* SDIO 总线等待超时（中断上下文为非阻塞，仅任务上下文生效）。 */
#define SD_BUS_TIMEOUT_MS 20u

/*
 * 说明：USB 框架的 USBDevice 库仅在 USBD_USE_CDC 打开时才会被纳入构建，
 * 它同时提供 USBD_LL_* / USBD_Desc 以及端点 FIFO 表 ep_def[]。
 * MSC 因此复用该 FIFO 表，把 bulk IN 端点改用表中已存在的 0x82
 *（-D MSC_EPIN_ADDR=0x82），bulk OUT 沿用 0x01。
 */

/*--------------------------------------------------------------------------*/
/* 存储回调                                                                  */
/*--------------------------------------------------------------------------*/

/* USB Mass Storage 标准 Inquiry 数据（36 字节：LUN 0）。 */
static int8_t msc_inquiry[] = {
	0x00, 0x80, 0x02, 0x02, 0x1F, 0x00, 0x00, 0x00,
	'a', '-', 'l', 'i', 't', 't', 'l', 'e',            /* Manufacturer: 8 */
	'c', 'a', 'r', ' ', 'M', 'S', 'C', ' ',
	'S', 'D', ' ', 'C', 'a', 'r', 'd', ' ',            /* Product: 16 */
	'0', '.', '0', '1'                                 /* Version: 4 */
};

static int8_t msc_init(uint8_t lun)
{
	(void)lun;
	return 0;
}

static int8_t msc_getcap(uint8_t lun, uint32_t *block_num, uint16_t *block_size)
{
	(void)lun;
	if (!sd_lock_media_ok()) {
		return -1;
	}
	SD_CardInfo_t info;
	if (SD_GetCardInfo(&info) != SD_OK) {
		return -1;
	}
	if (block_num) {
		*block_num = info.LogBlockNbr;
	}
	if (block_size) {
		*block_size = (uint16_t)info.LogBlockSize;
	}
	return 0;
}

static int8_t msc_ready(uint8_t lun)
{
	(void)lun;
	return sd_lock_media_ok() ? 0 : -1;
}

static int8_t msc_iswrite_protected(uint8_t lun)
{
	(void)lun;
	return 1;   /* 对 USB 主机恒为只读 */
}

static int8_t msc_read(uint8_t lun, uint8_t *buf, uint32_t blk_addr, uint16_t blk_len)
{
	(void)lun;
	static uint8_t s_read_errors = 0;

	sd_lock_usb_touch();          /* 标记 USB 主机正在读盘 */
	if (!sd_lock_media_ok()) {
		return -1;
	}
	if (!sd_bus_take(SD_BUS_TIMEOUT_MS)) {
		return -1;               /* 总线忙：不计介质故障，让主机重试 */
	}
	/* 本函数已持总线锁，须直接调底层读取；不可再调 MMC_disk_read——
	 * 它内部会二次获取同一个二值信号量，必然失败并误报 media error。 */
	int r = (SD_ReadBlocks(blk_addr, buf, blk_len) == SD_OK) ? 0 : 1;
	sd_bus_give();
	if (r != 0) {
		/* 连续 3 次真实读错才锁存，避免一次偶发错误锁死整盘 */
		if (++s_read_errors >= 3u) {
			sd_lock_media_error();
		}
		return -1;
	}
	s_read_errors = 0;
	return 0;
}

static int8_t msc_write(uint8_t lun, uint8_t *buf, uint32_t blk_addr, uint16_t blk_len)
{
	(void)lun; (void)buf; (void)blk_addr; (void)blk_len;
	return -1;                   /* 严禁经 USB-C 向 SD 卡写入 */
}

static int8_t msc_getmaxlun(void)
{
	return 0;
}

static USBD_StorageTypeDef s_msc_fops = {
	msc_init,
	msc_getcap,
	msc_ready,
	msc_iswrite_protected,
	msc_read,
	msc_write,
	msc_getmaxlun,
	msc_inquiry,
};

/*--------------------------------------------------------------------------*/
/* 设备启动                                                                  */
/*--------------------------------------------------------------------------*/

static USBD_HandleTypeDef s_hUsbMSC;

int usb_msc_hw_start(void)
{
	if (USBD_Init(&s_hUsbMSC, &USBD_Desc, 0) != USBD_OK) {
		return -1;
	}
	if (USBD_RegisterClass(&s_hUsbMSC, USBD_MSC_CLASS) != USBD_OK) {
		return -2;
	}
	if (USBD_MSC_RegisterStorage(&s_hUsbMSC, &s_msc_fops) != USBD_OK) {
		return -3;
	}
	if (USBD_Start(&s_hUsbMSC) != USBD_OK) {
		return -4;
	}
	return 0;
}

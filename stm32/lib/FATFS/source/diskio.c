/*-----------------------------------------------------------------------*/
/* Low level disk I/O module SKELETON for FatFs     (C)ChaN, 2025        */
/*-----------------------------------------------------------------------*/
/* If a working storage control module is available, it should be        */
/* attached to the FatFs via a glue function rather than modifying it.   */
/* This is an example of glue functions to attach various exsisting      */
/* storage control modules to the FatFs module with a defined API.       */
/*-----------------------------------------------------------------------*/

#include "ff.h"			/* Basic definitions of FatFs */
#include "diskio.h"		/* Declarations FatFs MAI */

/* Project glue */
#include "storage.h"

/*
 * This project configures FatFs with FF_VOLUMES=1 (see ffconf.h), so only
 * logical drive 0 will ever be used by the FatFs core.
 *
 * Map logical drive 0 to the SD card (MMC) implemented by MMC_disk_*.
 */
#define DEV_MMC		0	/* Map MMC/SD card to logical drive 0 */


/*-----------------------------------------------------------------------*/
/* Get Drive Status                                                      */
/*-----------------------------------------------------------------------*/

DSTATUS disk_status (
	BYTE pdrv		/* Physical drive nmuber to identify the drive */
)
{
	int result;

	if (pdrv != DEV_MMC) {
		return STA_NOINIT;
	}

	result = MMC_disk_status();
	return result ? STA_NOINIT : 0;
}



/*-----------------------------------------------------------------------*/
/* Inidialize a Drive                                                    */
/*-----------------------------------------------------------------------*/

DSTATUS disk_initialize (
	BYTE pdrv				/* Physical drive nmuber to identify the drive */
)
{
	int result;

	if (pdrv != DEV_MMC) {
		return STA_NOINIT;
	}

	result = MMC_disk_initialize();
	return result ? STA_NOINIT : 0;
}



/*-----------------------------------------------------------------------*/
/* Read Sector(s)                                                        */
/*-----------------------------------------------------------------------*/

DRESULT disk_read (
	BYTE pdrv,		/* Physical drive nmuber to identify the drive */
	BYTE *buff,		/* Data buffer to store read data */
	LBA_t sector,	/* Start sector in LBA */
	UINT count		/* Number of sectors to read */
)
{
	int result;

	if (pdrv != DEV_MMC) {
		return RES_PARERR;
	}

	result = MMC_disk_read(buff, (uint32_t)sector, count);
	return result ? RES_ERROR : RES_OK;
}



/*-----------------------------------------------------------------------*/
/* Write Sector(s)                                                       */
/*-----------------------------------------------------------------------*/

#if FF_FS_READONLY == 0

DRESULT disk_write (
	BYTE pdrv,			/* Physical drive nmuber to identify the drive */
	const BYTE *buff,	/* Data to be written */
	LBA_t sector,		/* Start sector in LBA */
	UINT count			/* Number of sectors to write */
)
{
	int result;

	if (pdrv != DEV_MMC) {
		return RES_PARERR;
	}

	result = MMC_disk_write(buff, (uint32_t)sector, count);
	return result ? RES_ERROR : RES_OK;
}

#endif


/*-----------------------------------------------------------------------*/
/* Miscellaneous Functions                                               */
/*-----------------------------------------------------------------------*/

DRESULT disk_ioctl (
	BYTE pdrv,		/* Physical drive nmuber (0..) */
	BYTE cmd,		/* Control code */
	void *buff		/* Buffer to send/receive control data */
)
{
	int result;

	if (pdrv != DEV_MMC) {
		return RES_PARERR;
	}

	result = MMC_disk_ioctl(cmd, buff);
	return result ? RES_ERROR : RES_OK;
}


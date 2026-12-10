/**
 * @file    fatfs_time.cpp
 * @brief   为 FatFs (FF_FS_NORTC=0) 提供时间戳回调
 * @note    时间源复用 RTC 的 Unix 时间戳；RTC 未初始化时返回固定日期。
 */

#include "timesync.h"

extern "C" {
#include "ff.h"   /* DWORD */
}

extern "C" DWORD get_fattime(void)
{
	uint32_t ts = RTC_GetUnixTimestamp();
	if (ts == 0) {
		/* RTC 未初始化：固定 2025-01-01 00:00:00 */
		return ((DWORD)(2025 - 1980) << 25) | (1u << 21) | (1u << 16);
	}

	uint32_t days = ts / 86400u;
	uint32_t rem  = ts % 86400u;
	int hour = (int)(rem / 3600u);
	int min  = (int)((rem % 3600u) / 60u);
	int sec  = (int)(rem % 60u);

	/* days since 1970-01-01 -> 公历 y/m/d */
	int z = (int)days + 719468;
	int era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	int y = (int)yoe + era * 400;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	unsigned d = doy - (153 * mp + 2) / 5 + 1;
	unsigned m = mp + (mp < 10 ? 3 : -9);
	y += (m <= 2);

	if (y < 1980) {
		y = 1980;
	}
	return ((DWORD)(y - 1980) << 25) | ((DWORD)m << 21) | ((DWORD)d << 16) |
	       ((DWORD)hour << 11) | ((DWORD)min << 5) | (DWORD)(sec / 2);
}

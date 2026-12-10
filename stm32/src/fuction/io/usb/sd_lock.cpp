#include "sd_lock.h"
#include "sd_storage.h"
#include "swo.h"

extern "C" {
#include "detect_sd.h"
#include "ff.h"
}

#include "FreeRTOS.h"
#include "task.h"

#include <string.h>

/*--- 8.3 文件名（FF_USE_LFN=0）-------------------------------------------*/
static const char kMain[] = "0:/LOG.BIN";   /* 固件主日志（定长二进制记录） */
static const char kTmp[]  = "0:/LOG.TMP";   /* USB 会话期间的临时日志 */
static const char kLck[]  = "0:/LOCK.LCK";  /* 旧固件残留锁标记（仅开机清理） */

/* USB 主机停止读盘多久后判定会话结束（ms）。 */
#define SD_USB_IDLE_MS 3000u

/* 【关键约束】主机读盘期间固件绝不碰 SDIO。
 * msc_read 在 USB 中断里跑，它的 sd_bus_take 是非阻塞的：只要撞上固件写卡的
 * 窗口就立即返回错误 → SCSI 报 HARDWARE_ERROR → CSW failed / BOT Reset →
 * 主机侧表现为卡顿数秒甚至掉盘。所以日志一律先进 RAM，只在主机空闲时成批落盘。 */
#define SD_SYNC_LINES  32u      /* 攒够多少行即可落盘（仅主机空闲时） */
#define SD_SYNC_MS     1000u    /* 或距上次落盘超过多久 */
#define SD_LOGBUF_SIZE 2048u    /* 会话期间最多在 RAM 里攒多少字节 */

static sd_sess_state_t s_state = SD_SESS_NORMAL;
static volatile uint8_t s_ready = 0;      /* 开机查卡成功且未被阻断 */
static volatile uint8_t s_alarm = 0;      /* 待输出的报警 */
static volatile uint32_t s_usb_activity = 0; /* USB 读活动计数（ISR 自增） */
static uint32_t s_usb_seen = 0;
static uint32_t s_last_act = 0;
static volatile uint8_t s_tmp_written = 0;   /* 本次会话是否真的写过 LOG.TMP */

static uint8_t s_iobuf[512];

/* 日志行缓冲（只在本任务内访问，无需额外锁）。 */
static uint8_t s_lbuf[SD_LOGBUF_SIZE];
static size_t s_lbuf_len = 0;
static uint32_t s_lbuf_lines = 0;
static uint32_t s_lbuf_ms = 0;

/* 主日志常开句柄：主机空闲时直接 f_write 进 FatFs 扇区缓冲，
 * 不足一个扇区时不会产生任何卡事务。 */
static FIL s_fil;
static uint8_t s_fil_open = 0;

/*--------------------------------------------------------------------------*/
/* FatFs 辅助（调用前须已挂载）                                              */
/*--------------------------------------------------------------------------*/

static int sd_file_exists(const char *path)
{
	FILINFO fno;
	return (f_stat(path, &fno) == FR_OK) ? 1 : 0;
}

static int sd_append(const char *path, const uint8_t *data, size_t len)
{
	if (sd_fatfs_mount() != 0) {
		return -1;
	}
	int ret = 0;
	FIL fil;
	UINT bw = 0;
	bool opened = false;
	FRESULT fr = f_open(&fil, path, FA_WRITE | FA_OPEN_APPEND);
	if (fr != FR_OK) {
		ret = -1;
	} else {
		opened = true;
		fr = f_write(&fil, data, (UINT)len, &bw);
		if (fr != FR_OK || bw != (UINT)len) {
			ret = -1;
		} else if (f_sync(&fil) != FR_OK) {
			ret = -1;
		}
	}
	if (opened) {
		(void)f_close(&fil);
	}
	sd_fatfs_unmount();
	return ret;
}

/* 主机是否正在（或刚刚）读盘。s_usb_activity 由中断自增、monitor 才消费，
 * 所以用“计数变化”来覆盖 monitor 200ms 的采样延迟。 */
static int sd_host_busy(void)
{
	return (s_state == SD_SESS_LOCKED) || (s_usb_activity != s_usb_seen);
}

/* 把缓冲一次性写出去：整个缓冲只花一次 mount/open/write/sync/close。 */
static int sd_buf_flush(const char *path)
{
	if (s_lbuf_len == 0) {
		return 0;
	}
	int rc = sd_append(path, s_lbuf, s_lbuf_len);
	s_lbuf_len = 0;
	s_lbuf_lines = 0;
	s_lbuf_ms = xTaskGetTickCount();
	return rc;
}

/*--- 主日志常开句柄 -------------------------------------------------------*/

static int sd_fil_open_main(void)
{
	if (s_fil_open) {
		return 0;
	}
	if (sd_fatfs_mount() != 0) {
		return -1;
	}
	if (f_open(&s_fil, kMain, FA_WRITE | FA_OPEN_APPEND) != FR_OK) {
		return -1;
	}
	s_fil_open = 1;
	s_lbuf_ms = xTaskGetTickCount();
	return 0;
}

/* 落盘但保持打开（这才是“攒满再写”的落盘点）。 */
static void sd_fil_sync(void)
{
	if (!s_fil_open) {
		return;
	}
	(void)f_sync(&s_fil);
	s_lbuf_lines = 0;
	s_lbuf_ms = xTaskGetTickCount();
}

static void sd_fil_close(void)
{
	if (!s_fil_open) {
		return;
	}
	(void)f_sync(&s_fil);
	(void)f_close(&s_fil);
	s_fil_open = 0;
	s_lbuf_lines = 0;
	s_lbuf_ms = xTaskGetTickCount();
}

/* 掉卡/写失败：只丢句柄，不再对卡做任何 I/O。 */
static void sd_fil_discard(void)
{
	s_fil_open = 0;
}

static int sd_append_file(const char *dst, const char *src)
{
	FIL in, out;
	UINT br = 0, bw = 0;
	int ret = 0;
	bool iopen = false, oopen = false;

	if (f_open(&in, src, FA_READ) != FR_OK) {
		return -1;
	}
	iopen = true;
	if (f_open(&out, dst, FA_WRITE | FA_OPEN_APPEND) != FR_OK) {
		ret = -1;
		goto out;
	}
	oopen = true;
	for (;;) {
		FRESULT fr = f_read(&in, s_iobuf, sizeof(s_iobuf), &br);
		if (fr != FR_OK) { ret = -1; break; }
		if (br == 0) break;
		fr = f_write(&out, s_iobuf, br, &bw);
		if (fr != FR_OK || bw != br) { ret = -1; break; }
	}
	if (ret == 0) {
		(void)f_sync(&out);
	}
out:
	if (oopen) { (void)f_close(&out); }
	if (iopen) { (void)f_close(&in); }
	return ret;
}

/*--------------------------------------------------------------------------*/
/* 会话切换                                                                  */
/*--------------------------------------------------------------------------*/

static int sd_lock_usb_begin(void)
{
	if (s_state != SD_SESS_NORMAL || !s_ready) {
		return -1;
	}
	/* 锁只在 RAM：主机读盘期间不碰 SDIO 总线，避免与 USB 读抢锁。 */
	s_tmp_written = 0;
	s_state = SD_SESS_LOCKED;
	Log.println("[usb] host read session begin -> firmware writes go to LOG.TMP");
	return 0;
}

static int sd_lock_usb_end(void)
{
	if (s_state != SD_SESS_LOCKED) {
		return 0;
	}
	/* 不做 LOG.TXT -> LOG.BAK 整文件备份（会与主机读盘抢总线）。
	 * 只有本次会话确实写过 LOG.TMP 时才需要挂载并合并。 */
	if (s_tmp_written) {
		/* 主日志句柄在会话期间一直开着，先收尾（此时已 3s 无主机读盘）。 */
		sd_fil_close();
		/* 会话期间攒在 RAM 里的行，此时一次性落 LOG.TMP。 */
		(void)sd_buf_flush(kTmp);
		if (sd_fatfs_mount() == 0) {
			if (sd_file_exists(kTmp)) {
				(void)sd_append_file(kMain, kTmp);
				(void)f_unlink(kTmp);
			}
			sd_fatfs_unmount();
		}
		s_tmp_written = 0;
	}
	s_state = SD_SESS_NORMAL;
	Log.println("[usb] host read done -> resume normal write");
	return 0;
}

/*--------------------------------------------------------------------------*/
/* 公开 API                                                                  */
/*--------------------------------------------------------------------------*/

void sd_lock_init(void)
{
	s_state = SD_SESS_NORMAL;
	s_ready = 0;
	s_alarm = 0;
	s_usb_activity = 0;
	s_usb_seen = 0;
	s_last_act = 0;
	s_tmp_written = 0;
	s_lbuf_len = 0;
	s_lbuf_lines = 0;
	s_lbuf_ms = 0;
	s_fil_open = 0;
}

int sd_lock_boot(void)
{
	/* 开机只查一次卡；之后中途移除不再构成新的卡检测。 */
	if (sd_detect_ensure_ready() != 0) {
		if (sd_detect_take_log_pending()) {
			Log.println("[sd] no card at boot -> SD / USB-MSC disabled until reset");
		}
		s_ready = 0;
		return -1;
	}
	s_ready = 1;

	/* 脏卡恢复：残留锁文件说明上次 USB 会话异常掉电。 */
	if (sd_fatfs_mount() == 0) {
		if (sd_file_exists(kLck)) {
			Log.println("[sd] dirty card: stale LOCK.LCK -> releasing lock");
			(void)f_unlink(kLck);
			if (sd_file_exists(kTmp)) {
				(void)f_unlink(kTmp);
				Log.println("[sd] dirty recovery: removed possibly-corrupt LOG.TMP");
			}
			Log.println("[sd] dirty recovery done, resume normal write");
		}
		sd_fatfs_unmount();
	}
	return 0;
}

sd_sess_state_t sd_lock_state(void)
{
	return s_state;
}

int sd_lock_media_ok(void)
{
	return (s_ready && s_state != SD_SESS_FAULT) ? 1 : 0;
}

void sd_lock_usb_touch(void)
{
	s_usb_activity++;
}

void sd_lock_media_error(void)
{
	/* 中断安全：仅置标志。 */
	s_alarm = 1;
	if (s_state != SD_SESS_FAULT) {
		s_state = SD_SESS_FAULT;
		s_ready = 0;
		sd_detect_block_ops();
	}
}

void sd_lock_monitor(void)
{
	if (s_alarm) {
		s_alarm = 0;
		Log.println("[ALARM] SD media error (card removed during I/O) -> SD released; reset to re-enable");
	}
	if (s_state == SD_SESS_FAULT) {
		sd_fil_discard();   /* 掉卡后只丢句柄，不再对卡做任何 I/O */
		return;
	}

	/* 主机空闲时才允许 sync：句柄常开，阈值到了落一次盘。 */
	if (!sd_host_busy() && s_fil_open &&
	    (s_lbuf_lines >= SD_SYNC_LINES ||
	     (xTaskGetTickCount() - s_lbuf_ms) >= pdMS_TO_TICKS(SD_SYNC_MS))) {
		sd_fil_sync();
	}

	uint32_t act = s_usb_activity;
	if (act != s_usb_seen) {
		s_usb_seen = act;
		s_last_act = xTaskGetTickCount();
		if (s_state == SD_SESS_NORMAL) {
			(void)sd_lock_usb_begin();
		}
		return;
	}

	if (s_state == SD_SESS_LOCKED &&
	    (xTaskGetTickCount() - s_last_act) > pdMS_TO_TICKS(SD_USB_IDLE_MS)) {
		(void)sd_lock_usb_end();
	}
}

int sd_lock_write(const uint8_t *data, size_t len)
{
	if (data == NULL || len == 0) {
		return 0;
	}
	if (!s_ready || s_state == SD_SESS_FAULT) {
		return -1;
	}

	/* 主机在（或刚）读盘：只进 RAM，绝不碰 SDIO，留给会话结束统一落 LOG.TMP。 */
	if (sd_host_busy()) {
		if (len > sizeof(s_lbuf) - s_lbuf_len) {
			return -1;   /* 缓冲满：丢本条，不当介质故障锁存 */
		}
		memcpy(s_lbuf + s_lbuf_len, data, len);
		s_lbuf_len += len;
		s_lbuf_lines++;
		s_tmp_written = 1;
		return 0;
	}

	/* 主机空闲：直接写常开句柄，不足一个扇区时 0 次卡事务。 */
	if (sd_fil_open_main() != 0) {
		return -1;
	}
	UINT bw = 0;
	if (f_write(&s_fil, data, (UINT)len, &bw) != FR_OK || bw != (UINT)len) {
		sd_fil_discard();
		sd_lock_media_error();
		return -1;
	}
	s_lbuf_lines++;

	/* 满 N 行或满 1 秒才 sync（sync 才会写 FAT/目录/FSInfo）。 */
	if (s_lbuf_lines >= SD_SYNC_LINES ||
	    (xTaskGetTickCount() - s_lbuf_ms) >= pdMS_TO_TICKS(SD_SYNC_MS)) {
		sd_fil_sync();
	}
	return 0;
}

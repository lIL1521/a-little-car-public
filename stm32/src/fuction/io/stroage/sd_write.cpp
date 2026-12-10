#include <Arduino.h>
#include "sd_storage.h"
#include "swo.h"

extern "C" {
#include "detect_sd.h"
}

extern "C" {
#include "ff.h"
#include "diskio.h"
}

#include <string.h>

static void sd_print_fresult(const char *prefix, FRESULT fr)
{
	Log.print(prefix);
	Log.print(" (FRESULT=");
	Log.print((int)fr);
	Log.println(")");
}

static bool sd_build_dir_prefix(const char *path, char *out_dir, size_t out_dir_size)
{
	if (!path || !out_dir || out_dir_size == 0) {
		return false;
	}
	const char *slash = strrchr(path, '/');
	if (!slash) {
		return false;
	}
	size_t dir_len = (size_t)(slash - path);
	if (dir_len == 0 || dir_len >= out_dir_size) {
		return false;
	}
	memcpy(out_dir, path, dir_len);
	out_dir[dir_len] = '\0';
	return true;
}

static int sd_write_file_overwrite_atomic(const char *path, const uint8_t *data, size_t len)
{
	char dir[96];
	char tmp_path[128];
	char bak_path[128];
	if (!sd_build_dir_prefix(path, dir, sizeof(dir))) {
		return -20;
	}
	if (snprintf(tmp_path, sizeof(tmp_path), "%s/%s", dir, "WRTMP.TMP") <= 0) {
		return -21;
	}
	if (snprintf(bak_path, sizeof(bak_path), "%s/%s", dir, "WRBAK.BAK") <= 0) {
		return -22;
	}

	int ret = 0;
	bool opened = false;
	FIL fil;
	UINT bw = 0;

	FRESULT fr = f_open(&fil, tmp_path, FA_WRITE | FA_CREATE_ALWAYS);
	if (fr != FR_OK) {
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] f_open(tmp) failed; blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		return (int)fr ? (int)fr : -2;
	}
	opened = true;

	fr = f_write(&fil, data, (UINT)len, &bw);
	if (fr != FR_OK) {
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] f_write failed; blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		ret = (int)fr ? (int)fr : -3;
		goto out;
	}
	if (bw != (UINT)len) {
		Log.println("[sd] short write");
		ret = -4;
		goto out;
	}

	fr = f_sync(&fil);
	if (fr != FR_OK) {
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] f_sync failed; blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		ret = (int)fr ? (int)fr : -5;
		goto out;
	}
	(void)disk_ioctl(0, CTRL_SYNC, 0);

out:
	if (opened) {
		(void)f_close(&fil);
	}
	if (ret != 0) {
		(void)f_unlink(tmp_path);
		return ret;
	}

	/* Two-phase replace: move old to bak, move tmp to target, then delete bak. */
	bool had_old = false;
	FILINFO fno;
	fr = f_stat(path, &fno);
	if (fr == FR_OK) {
		had_old = true;
		(void)f_unlink(bak_path);
		fr = f_rename(path, bak_path);
		if (fr != FR_OK) {
			if (sd_detect_note_fresult((int)fr)) {
				Log.print("[sd] f_rename(old->bak) failed; blocking sd operations (FRESULT=");
				Log.print((int)fr);
				Log.println(")");
			}
			(void)f_unlink(tmp_path);
			return (int)fr ? (int)fr : -6;
		}
	}

	fr = f_rename(tmp_path, path);
	if (fr != FR_OK) {
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] f_rename(tmp->target) failed; blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		/* Try to restore old file if we moved it away. */
		if (had_old) {
			(void)f_unlink(path);
			(void)f_rename(bak_path, path);
		}
		(void)f_unlink(tmp_path);
		return (int)fr ? (int)fr : -7;
	}

	(void)disk_ioctl(0, CTRL_SYNC, 0);
	if (had_old) {
		(void)f_unlink(bak_path);
	}
	return 0;
}

int sd_write_file(const char *path, const uint8_t *data, size_t len, int append)
{
	if (!path || (!data && len != 0)) {
		return -1;
	}

	int rc = sd_fatfs_mount();
	if (rc != 0) {
		return rc;
	}

	/* Crash-safety: for overwrite writes, prefer temp+rename update. */
	if (!append) {
		int ar = sd_write_file_overwrite_atomic(path, data, len);
		int urc = sd_fatfs_unmount();
		if (ar == 0 && urc != 0) {
			return urc;
		}
		return ar;
	}

	int ret = 0;
	bool opened = false;
	FIL fil;
	UINT bw = 0;

	BYTE mode = FA_WRITE;
	mode |= (append ? FA_OPEN_APPEND : FA_CREATE_ALWAYS);

	FRESULT fr = f_open(&fil, path, mode);
	if (fr != FR_OK) {
		sd_print_fresult("[sd] f_open(write) failed", fr);
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] write not permitted/unready; blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		ret = (int)fr ? (int)fr : -2;
		goto out;
	}
	opened = true;

	fr = f_write(&fil, data, (UINT)len, &bw);
	if (fr != FR_OK) {
		sd_print_fresult("[sd] f_write failed", fr);
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] write I/O error (card removed?); blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		ret = (int)fr ? (int)fr : -3;
		goto out;
	}
	if (bw != (UINT)len) {
		Log.println("[sd] short write");
		ret = -4;
		goto out;
	}

	fr = f_sync(&fil);
	if (fr != FR_OK) {
		sd_print_fresult("[sd] f_sync failed", fr);
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] sync failed (card removed?); blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		ret = (int)fr ? (int)fr : -5;
		goto out;
	}
	(void)disk_ioctl(0, CTRL_SYNC, 0);

	ret = 0;

out:
	if (opened) {
		(void)f_close(&fil);
	}
	{
		int urc = sd_fatfs_unmount();
		if (ret == 0 && urc != 0) {
			return urc;
		}
	}
	return ret;
}

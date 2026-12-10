#include <Arduino.h>
#include "sd_storage.h"
#include "swo.h"

extern "C" {
#include "detect_sd.h"
#include "ff.h"
}

static void sd_print_fresult(const char *prefix, FRESULT fr)
{
	Log.print(prefix);
	Log.print(" (FRESULT=");
	Log.print((int)fr);
	Log.println(")");
}

int sd_read_file(const char *path, uint8_t *out_buf, size_t out_buf_size, size_t *out_read)
{
	if (!path || !out_buf || out_buf_size == 0) {
		return -1;
	}
	if (out_read) {
		*out_read = 0;
	}

	int rc = sd_fatfs_mount();
	if (rc != 0) {
		return rc;
	}

	int ret = 0;
	bool opened = false;
	FIL fil;
	UINT br = 0;

	FRESULT fr = f_open(&fil, path, FA_READ);
	if (fr != FR_OK) {
		sd_print_fresult("[sd] f_open(read) failed", fr);
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] read not ready (card removed?); blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		ret = (int)fr ? (int)fr : -2;
		goto out;
	}
	opened = true;

	fr = f_read(&fil, out_buf, (UINT)out_buf_size, &br);
	if (fr != FR_OK) {
		sd_print_fresult("[sd] f_read failed", fr);
		if (sd_detect_note_fresult((int)fr)) {
			Log.print("[sd] read I/O error (card removed?); blocking sd operations (FRESULT=");
			Log.print((int)fr);
			Log.println(")");
		}
		ret = (int)fr ? (int)fr : -3;
		goto out;
	}

	if (out_read) {
		*out_read = (size_t)br;
	}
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
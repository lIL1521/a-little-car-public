#include <Arduino.h>
#include "sd_storage.h"
#include "swo.h"

extern "C" {
#include "detect_sd.h"
}

extern "C" {
#include "ff.h"
}

static const char *kSdDrive = "0:";

static FATFS s_fs;
static int s_mounted = 0;

static void sd_print_fresult(const char *prefix, FRESULT fr)
{
	Log.print(prefix);
	Log.print(" (FRESULT=");
	Log.print((int)fr);
	Log.println(")");
}

int sd_fatfs_mount(void)
{
	if (s_mounted) {
		return 0;
	}

	int drc = sd_detect_ensure_ready();
	if (drc != 0) {
		if (sd_detect_take_log_pending()) {
			Log.println("[sd] card not present/ready; blocking sd operations");
		}
		return drc;
	}

	FRESULT fr = f_mount(&s_fs, kSdDrive, 1);
	if (fr != FR_OK) {
		sd_print_fresult("[sd] f_mount failed", fr);
		return (int)fr ? (int)fr : -1;
	}

	s_mounted = 1;
	return 0;
}

int sd_fatfs_unmount(void)
{
	FRESULT fr = f_mount((FATFS *)0, kSdDrive, 0);
	if (fr != FR_OK) {
		sd_print_fresult("[sd] f_mount(unmount) failed", fr);
		return (int)fr ? (int)fr : -1;
	}
	s_mounted = 0;
	return 0;
}

int sd_test_rw(void)
{
	const char *path = "0:/sd_test.txt";
	const char *payload = "hello fatfs\r\n";
	uint8_t read_buf[64] = {0};
	size_t read_len = 0;

	Log.println("[sd] test start");

	int rc = sd_write_file(path, (const uint8_t *)payload, strlen(payload), 0);
	if (rc != 0) {
		Log.println("[sd] write failed");
		return rc;
	}

	rc = sd_read_file(path, read_buf, sizeof(read_buf) - 1, &read_len);
	if (rc != 0) {
		Log.println("[sd] read failed");
		return rc;
	}

	read_buf[read_len] = 0;
	Log.print("[sd] read back: ");
	Log.println((const char *)read_buf);

	if (read_len != strlen(payload) || memcmp(read_buf, payload, strlen(payload)) != 0) {
		Log.println("[sd] verify failed");
		return -2;
	}

	Log.println("[sd] test ok");
	return 0;
}

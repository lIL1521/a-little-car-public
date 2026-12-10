#include "detect_sd.h"
#include "storage.h"
#include "ff.h"

volatile uint8_t g_sd_card_blocked = 0;
volatile uint8_t g_sd_card_ready = 0;

static volatile uint8_t s_sd_log_pending = 0;

int sd_detect_ensure_ready(void)
{
	if (g_sd_card_blocked) {
		/* Already known-bad; keep blocking to avoid repeated init attempts. */
		return -100;
	}

	/* Probe/init through the FatFs diskio glue API. */
	if (MMC_disk_initialize() != 0) {
		g_sd_card_ready = 0;
		g_sd_card_blocked = 1;
		s_sd_log_pending = 1;
		return -101;
	}
	if (MMC_disk_status() != 0) {
		g_sd_card_ready = 0;
		g_sd_card_blocked = 1;
		s_sd_log_pending = 1;
		return -102;
	}

	g_sd_card_ready = 1;
	return 0;
}

void sd_detect_block_ops(void)
{
	if (!g_sd_card_blocked) {
		g_sd_card_blocked = 1;
		g_sd_card_ready = 0;
		s_sd_log_pending = 1;
	}
}

int sd_detect_should_block_fresult(int fr)
{
	switch ((FRESULT)fr) {
	case FR_DISK_ERR:
	case FR_INT_ERR:
	case FR_NOT_READY:
	case FR_INVALID_DRIVE:
	case FR_WRITE_PROTECTED:
	case FR_DENIED:
		return 1;
	default:
		return 0;
	}
}

int sd_detect_note_fresult(int fr)
{
	if (sd_detect_should_block_fresult(fr)) {
		sd_detect_block_ops();
		return sd_detect_take_log_pending();
	}
	return 0;
}

void sd_detect_clear_block(void)
{
	g_sd_card_blocked = 0;
	g_sd_card_ready = 0;
}

int sd_detect_take_log_pending(void)
{
	if (s_sd_log_pending) {
		s_sd_log_pending = 0;
		return 1;
	}
	return 0;
}

#ifndef __SD_STORAGE_H
#define __SD_STORAGE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

/*
 * Minimal FatFs-based SD card file access helpers.
 *
 * Notes:
 * - This project maps the SD card to FatFs logical drive 0.
 * - Use paths like "0:/test.txt".
 */

/** Mount SD card filesystem (FatFs logical drive 0). */
int sd_fatfs_mount(void);

/** Unmount SD card filesystem. */
int sd_fatfs_unmount(void);

/**
 * Read a file into a buffer.
 * @return 0 on success, non-zero on failure.
 */
int sd_read_file(const char *path, uint8_t *out_buf, size_t out_buf_size, size_t *out_read);

/**
 * Write a buffer to a file.
 * @param append 0: truncate/create, non-zero: append (create if missing)
 * @return 0 on success, non-zero on failure.
 */
int sd_write_file(const char *path, const uint8_t *data, size_t len, int append);

/**
 * SD card read/write self-test: write pattern then read back and verify.
 * @return 0 on success, non-zero on failure.
 */
int sd_test_rw(void);

#ifdef __cplusplus
}
#endif

#endif /* __SD_STORAGE_H */

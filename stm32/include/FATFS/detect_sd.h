#ifndef __DETECT_SD_H
#define __DETECT_SD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/**
 * Shared SD-card presence/blocking state.
 *
 * Policy:
 * - sd_detect_ensure_ready() performs a one-time probe via MMC_disk_*.
 * - On failure it sets a global block flag to prevent repeated expensive retries.
 * - Call sd_detect_clear_block() if you want to re-probe after inserting a card.
 */

/** 1 if SD operations are currently blocked due to missing/unready card. */
extern volatile uint8_t g_sd_card_blocked;

/** 1 if SD card was successfully initialized and reported ready. */
extern volatile uint8_t g_sd_card_ready;

/**
 * Ensure SD card is present/ready.
 * @return 0 if ready; negative on failure.
 */
int sd_detect_ensure_ready(void);

/**
 * Force-block further SD operations (e.g. card removed during I/O, write-protected).
 * Sets g_sd_card_blocked=1 and marks a one-shot log as pending.
 */
void sd_detect_block_ops(void);

/**
 * Check if a FatFs FRESULT indicates a fatal SD condition worth blocking future ops.
 * Pass the numeric value of FRESULT.
 * @return 1 if it should block, 0 otherwise.
 */
int sd_detect_should_block_fresult(int fr);

/**
 * Observe a FatFs FRESULT.
 * If it indicates fatal media condition (e.g. removed / not-ready / write-protected),
 * this will block further ops and return whether a one-shot log should be printed.
 *
 * @return 1 if caller should print a log line now, 0 otherwise.
 */
int sd_detect_note_fresult(int fr);

/**
 * Clear the block flag to allow future probing.
 * (Does not force initialize.)
 */
void sd_detect_clear_block(void);

/**
 * If a "no card" log should be emitted, returns 1 and clears the pending flag.
 * Otherwise returns 0.
 */
int sd_detect_take_log_pending(void);

#ifdef __cplusplus
}
#endif

#endif /* __DETECT_SD_H */

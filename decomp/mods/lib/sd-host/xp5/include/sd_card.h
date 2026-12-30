#ifndef SD_CARD_H
#define SD_CARD_H

#include "sd_host.h"

/*
 * Initialize an SD v1/v2 card through CMD16, then select four-bit bus mode
 * with ACMD6. Host clock, board power, and pin routing must already be
 * initialized. The delay callback waits ten caller-defined units between
 * ACMD41 readiness attempts.
 *
 * If stage is non-NULL, it is set to zero on entry, then updated to the
 * current monotonic phase: 1 CMD0, 2 CMD8, 3 initial CMD55/ACMD41 OCR probe,
 * 4 OCR-ready loop (or a non-timeout failure during it), 5 CMD2, 6 CMD3,
 * 7 CMD9, 8 CMD7, 9 CMD16, 10 RCA CMD55/ACMD6, and 11 transfer-clock setup.
 * During the OCR-ready loop, timeout stages 12 and 13 identify a timed-out
 * CMD55 or ACMD41 respectively. If all 300 ACMD41 calls succeed without
 * OCR ready, stages 14, 15, and 16 distinguish all-zero, one constant
 * nonzero, and changing response words read by this loader.
 * Optional ocr_trace records the probe word, retry argument, first and last
 * retry words before and after command-complete W1C, and their normal-status
 * samples and present-state words before W1C, plus the CMD55 responses
 * preceding the first and last retries. These
 * are controller register observations, not proof of distinct card replies.
 *
 * This path does not issue MMC CMD1 or negotiate optional speed modes.
 */
int sd_card_initialize(uintptr_t host_base, uint32_t poll_limit,
                           sd_wait_fn delay_ticks, void *delay_context,
                           struct sd_card *card, uint32_t *stage,
                           struct sd_card_ocr_trace *ocr_trace);

/*
 * The card on a host the boot ROM already set up (the X-E5's SD start, whose
 * cold board sequence stopped on the camera): reset the command and data
 * lines, run the identification clock (divider 0xfa) until it is stable,
 * initialize the card, then set the interface control's transfer bits
 * (0x00c2). The board's clock gate and reset must already be released. The
 * delay callback waits milliseconds. The card is not mounted. The step names
 * what failed, the code is that step's result (SD_HOST_HANDSHAKE_TIMEOUT for
 * the clock); callers map both to their own error codes.
 */
enum sd_inherited_step {
    SD_INHERITED_READY = 0,
    SD_INHERITED_LINES,
    SD_INHERITED_CLOCK,
    SD_INHERITED_CARD,
};

struct sd_inherited_result {
    enum sd_inherited_step step;
    int code;
};

struct sd_inherited_result sd_card_initialize_inherited(uintptr_t host_base, uint32_t poll_limit,
                                                        sd_wait_fn delay, void *delay_context,
                                                        struct sd_card *card);

/* Poll CMD13 until the card's Ready-for-Data status bit is set. */
int sd_card_wait_ready(uintptr_t host_base,
                           const struct sd_card *card,
                           uint32_t poll_limit,
                           sd_wait_fn delay_ticks, void *delay_context);

/* Poll CMD13 for transfer state AND Ready-for-Data, with a caller bound. */
int sd_card_wait_transfer_state(uintptr_t host_base, const struct sd_card *card,
                                uint32_t poll_limit, uint32_t attempts,
                                sd_wait_fn delay_ticks, void *delay_context);

/* Capacity-checked block wrappers; writes wait for CMD13 Ready-for-Data. */
int sd_card_read_blocks(uintptr_t host_base,
                            const struct sd_card *card, uint32_t lba,
                            uint32_t sector_count, uint8_t *buffer,
                            uint32_t poll_limit, sd_wait_fn delay_ticks,
                            void *delay_context, uint32_t *response0,
                            uint16_t *error_status);

int sd_card_write_blocks(uintptr_t host_base,
                             const struct sd_card *card, uint32_t lba,
                             uint32_t sector_count, const uint8_t *buffer,
                             uint32_t poll_limit, sd_wait_fn delay_ticks,
                             void *delay_context, uint32_t *response0,
                             uint16_t *error_status);

#endif

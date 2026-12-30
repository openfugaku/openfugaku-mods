#ifndef SD_PIO_H
#define SD_PIO_H

#include <stdint.h>

#include "fm_sd_session.h"

/* Issue a command-only request word and return 0..4 raw response registers.
 * Optional observation records the final normal-status sample before its W1C
 * acknowledgment, the response register before that acknowledgment, and
 * the present-state register at completion, and the corresponding
 * error-status sample, if any. The usual response output
 * retains the post-acknowledgment read used by this command path. */
int sd_command(uintptr_t host_base, uint32_t request_word,
                   uint32_t argument, uint32_t *response,
                   uint32_t response_words, uint32_t poll_limit,
                   uint16_t *error_status,
                   struct sd_command_observation *observation);

/*
 * Transfer 1..65535 sectors through the XM5 controller's PIO data port.
 *
 * Preconditions: controller 0 is initialized; the card is selected and ready
 * for 512-byte block transfers; the OCR CCS value comes from card init; and
 * buffer addresses are valid CPU-readable/writable memory. poll_limit bounds
 * each individual status wait, rather than measuring elapsed time.
 *
 * response0 and error_status are optional outputs. The stock R1 error mask is
 * checked before moving data. A successful write means the host completed the
 * transfer; callers that need confirmed card-program completion must issue
 * and validate the appropriate card-status command.
 */
int sd_pio_read(uintptr_t host_base, uint32_t ocr_ccs,
                    uint32_t lba, uint32_t sector_count, uint8_t *buffer,
                    uint32_t poll_limit, uint32_t *response0,
                    uint16_t *error_status);

int sd_pio_write(uintptr_t host_base, uint32_t ocr_ccs,
                     uint32_t lba, uint32_t sector_count,
                     const uint8_t *buffer, uint32_t poll_limit,
                     uint32_t *response0, uint16_t *error_status);

#ifdef MARBLE_SD_SPEED
/* Speed options (XP5 speed loader). SDMA: the caller sets
 * sd_dma_mode = 1 (try) and the DRAM window [sd_dma_lo, sd_dma_hi); sd_pio_read then uses SDMA
 * for 4-byte aligned buffers inside it after a one-sector PIO-versus-SDMA self-test (mode 2),
 * or PIO for good after any failure (mode 3). Status bytes of CMD6 arrive in status[]. */
extern volatile uint32_t sd_dma_mode;
extern volatile uint64_t sd_dma_lo, sd_dma_hi;
extern volatile uint32_t sd_dma_why, sd_dma_err, sd_dma_caps;
int sd_pio_switch_function(uintptr_t host_base, uint32_t argument,
                           uint32_t status[16], uint32_t poll_limit);
#endif

#endif

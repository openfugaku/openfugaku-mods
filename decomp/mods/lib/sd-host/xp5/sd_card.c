#include "sd_card.h"
#include "sd_pio.h"
#include "fm_sd_identify.h"

#define SDHCI_CLOCK_CONTROL 0x2cu
#define CLOCK_INTERNAL_ENABLE 1u
#define CLOCK_INTERNAL_STABLE 2u
#define CLOCK_CARD_ENABLE 4u
/* Marble SD hosts report a 48 MHz base clock (capabilities 0x25e830b0,
 * captured at the X100VI boot ROM's SD handoff). Divider 1 gives
 * 48 / (2 * 1) = 24 MHz, the clock the boot ROM itself loads the card at,
 * within the 25 MHz default-speed limit. */
#define TRANSFER_CLOCK_DIVIDER 1u

/* Card setup runs at the slow identification clock. Once the card is in
 * transfer state, run the bus at the default-speed transfer clock. */
static int set_transfer_clock(uintptr_t host_base, uint32_t poll_limit)
{
    volatile uint16_t *clock = (volatile uint16_t *)(host_base + SDHCI_CLOCK_CONTROL);
    *clock = (uint16_t)(*clock & ~CLOCK_CARD_ENABLE);
    *clock = (uint16_t)((TRANSFER_CLOCK_DIVIDER << 8) | CLOCK_INTERNAL_ENABLE);
    while ((*clock & CLOCK_INTERNAL_STABLE) == 0)
        if (poll_limit-- == 0) return SD_PIO_TIMEOUT;
    *clock = (uint16_t)(*clock | CLOCK_CARD_ENABLE);
    return SD_PIO_OK;
}

int sd_card_initialize(uintptr_t host_base, uint32_t poll_limit,
                           sd_wait_fn delay_ticks, void *delay_context,
                           struct sd_card *card, uint32_t *stage,
                           struct sd_card_ocr_trace *ocr_trace)
{
    uint32_t response[4] = {0, 0, 0, 0};
    uint16_t error_status = 0;
    int v2_compatible = 0;
    int result;

    if (stage != 0) *stage = 0;
    if (ocr_trace != 0) *ocr_trace = (struct sd_card_ocr_trace){0};
    if (host_base == 0 || poll_limit == 0 || delay_ticks == 0 || card == 0)
        return SD_PIO_INVALID_ARGUMENT;

    card->ocr = 0;
    card->rca = 0;
    card->ocr_ccs = 0;
    card->v2_compatible = 0;
    card->capacity_bytes = 0;
    card->sector_count = 0;

    if (stage != 0) *stage = 1;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD0, 0, response, 0, poll_limit,
                     &error_status);
    if (result != SD_PIO_OK) return result;

    if (stage != 0) *stage = 2;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD8, 0x000001aau, response, 1,
                     poll_limit, &error_status);
    if (result == SD_PIO_CONTROLLER_ERROR &&
        (error_status & FM_SD_SDHCI_ERROR_COMMAND_TIMEOUT) != 0) {
        int reset_result = sd_host_reset_lines(
            host_base, delay_ticks, delay_context);
        if (reset_result != 0) return reset_result;
    } else if (result != SD_PIO_OK) {
        return result;
    } else {
        if ((response[0] & 0x00000fffu) == 0x000001aau) {
            v2_compatible = 1;
        } else if ((response[0] & FM_SD_R1_ERROR_MASK) != FM_SD_R1_ILLEGAL_COMMAND) {
            return SD_PIO_CARD_ERROR;
        }
    }

    uint32_t probe_ocr = 0;
    uint32_t probe_cmd55 = 0;
    if (stage != 0) *stage = 3;
    result = FM_SDProtocol_command_app_r1(sd_command, host_base, 0, poll_limit, &probe_ocr,
                            &error_status, 0, 0, &probe_cmd55);
    if (result == SD_PIO_OK && (probe_cmd55 & FM_SD_R1_COM_CRC_ERROR) != 0) {
        /* The card dropped the previous command (CMD8) for a bad CRC, so the
         * CMD8 result read above may be stale. Resend CMD8 once, then probe
         * again. */
        result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD8, 0x000001aau, response, 1,
                         poll_limit, &error_status);
        if (result == SD_PIO_OK) {
            v2_compatible = (response[0] & 0x00000fffu) == 0x000001aau;
        } else if (result == SD_PIO_CONTROLLER_ERROR &&
                   (error_status & FM_SD_SDHCI_ERROR_COMMAND_TIMEOUT) != 0) {
            int reset_result = sd_host_reset_lines(
                host_base, delay_ticks, delay_context);
            if (reset_result != 0) return reset_result;
            v2_compatible = 0;
        } else {
            return result;
        }
        probe_ocr = 0;
        result = FM_SDProtocol_command_app(sd_command, host_base, 0, poll_limit, &probe_ocr,
                             &error_status);
    }
    if (result != SD_PIO_OK) return result;
    if (ocr_trace != 0) ocr_trace->probe_ocr = probe_ocr;
    if ((probe_ocr & FM_SD_OCR_MINIMUM_VOLTAGE_WINDOW) == 0)
        return SD_PIO_CARD_ERROR;

    uint32_t ocr_request = probe_ocr & FM_SD_OCR_VOLTAGE_MASK;
    ocr_request |= v2_compatible ? FM_SD_OCR_SD_V2_REQUEST : FM_SD_OCR_SD_V1_REQUEST;
    if (ocr_trace != 0) ocr_trace->retry_argument = ocr_request;

    if (stage != 0) *stage = 4;
    result = FM_SDProtocol_wait_for_ocr_ready(sd_command, host_base, ocr_request, poll_limit,
                                delay_ticks, delay_context, &card->ocr,
                                stage, ocr_trace);
    if (result != SD_PIO_OK) return result;

    if (stage != 0) *stage = 5;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD2, 0, response, 4, poll_limit,
                     &error_status);
    if (result != SD_PIO_OK) return result;

    if (stage != 0) *stage = 6;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD3, 0, response, 1, poll_limit,
                     &error_status);
    if (result != SD_PIO_OK) return result;
    if ((response[0] & FM_SD_R6_ERROR_MASK) != 0)
        return SD_PIO_CARD_ERROR;
    card->rca = (uint16_t)(response[0] >> 16);
    if (card->rca == 0) return SD_PIO_CARD_ERROR;

    if (stage != 0) *stage = 7;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD9, (uint32_t)card->rca << 16,
                     response, 4, poll_limit, &error_status);
    if (result != SD_PIO_OK) return result;
    result = FM_SDProtocol_parseCsd(response, &card->capacity_bytes);
    if (result != SD_PIO_OK) return result;
    card->sector_count = card->capacity_bytes >> 9;

    if (stage != 0) *stage = 8;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD7, (uint32_t)card->rca << 16,
                     response, 1, poll_limit, &error_status);
    if (result != SD_PIO_OK) return result;
    if ((response[0] & FM_SD_R1_ERROR_MASK) != 0)
        return SD_PIO_CARD_ERROR;

    if (stage != 0) *stage = 9;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD16, 512, response, 1,
                     poll_limit, &error_status);
    if (result != SD_PIO_OK) return result;
    if ((response[0] & FM_SD_R1_ERROR_MASK) != 0)
        return SD_PIO_CARD_ERROR;

    if (stage != 0) *stage = 10;
    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD55,
                     (uint32_t)card->rca << 16, response, 1, poll_limit,
                     &error_status);
    if (result != SD_PIO_OK) return result;
    if ((response[0] & FM_SD_R1_ERROR_MASK) != 0)
        return SD_PIO_CARD_ERROR;

    result = FM_SDProtocol_command(sd_command, host_base, FM_SD_ACMD6, 2, response, 1, poll_limit,
                     &error_status);
    if (result != SD_PIO_OK) return result;
    if ((response[0] & FM_SD_R1_ERROR_MASK) != 0)
        return SD_PIO_CARD_ERROR;

    card->ocr_ccs = (uint8_t)((card->ocr & FM_SD_OCR_HIGH_CAPACITY) != 0);
    card->v2_compatible = (uint8_t)v2_compatible;
    if (stage != 0) *stage = 11;
    return set_transfer_clock(host_base, poll_limit);
}

int sd_card_wait_ready(uintptr_t host_base,
                           const struct sd_card *card,
                           uint32_t poll_limit,
                           sd_wait_fn delay_ticks, void *delay_context)
{
    if (host_base == 0 || card == 0 || card->rca == 0 || poll_limit == 0 ||
        delay_ticks == 0)
        return SD_PIO_INVALID_ARGUMENT;

    for (uint32_t attempt = 0; attempt < FM_SD_CARD_STATUS_ATTEMPTS; ++attempt) {
        uint32_t response[4] = {0, 0, 0, 0};
        uint16_t error_status = 0;
        int result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD13,
                             (uint32_t)card->rca << 16, response, 1,
                             poll_limit, &error_status);
        if (result != SD_PIO_OK) return result;
        if ((response[0] & FM_SD_R1_ERROR_MASK) != 0)
            return SD_PIO_CARD_ERROR;
        if ((response[0] & FM_SD_R1_READY_FOR_DATA) != 0)
            return SD_PIO_OK;
        if (attempt + 1u != FM_SD_CARD_STATUS_ATTEMPTS)
            delay_ticks(delay_context, 1);
    }

    return SD_PIO_TIMEOUT;
}

/* The caller chooses the duration: one delay unit between status polls.
 * Ready-for-Data alone can be asserted while the card is still programming. */
int sd_card_wait_transfer_state(uintptr_t host_base, const struct sd_card *card,
                                uint32_t poll_limit, uint32_t attempts,
                                sd_wait_fn delay_ticks, void *delay_context)
{
    if (!host_base || !card || !card->rca || !poll_limit || !attempts || !delay_ticks)
        return SD_PIO_INVALID_ARGUMENT;
    for (uint32_t i = 0; i < attempts; ++i) {
        uint32_t response[4] = {0, 0, 0, 0};
        uint16_t error = 0;
        int result = FM_SDProtocol_command(sd_command, host_base, FM_SD_CMD13, (uint32_t)card->rca << 16,
                             response, 1, poll_limit, &error);
        if (result) return result;
        if (response[0] & FM_SD_R1_ERROR_MASK) return SD_PIO_CARD_ERROR;
        if (FM_SD_TRANSFER_STATE(response[0]) && (response[0] & FM_SD_R1_READY_FOR_DATA))
            return SD_PIO_OK;
        if (i + 1u < attempts) delay_ticks(delay_context, 1);
    }
    return SD_PIO_TIMEOUT;
}

int sd_card_read_blocks(uintptr_t host_base,
                            const struct sd_card *card, uint32_t lba,
                            uint32_t sector_count, uint8_t *buffer,
                            uint32_t poll_limit, sd_wait_fn delay_ticks,
                            void *delay_context, uint32_t *response0,
                            uint16_t *error_status)
{
    if (host_base == 0 || card == 0 || card->rca == 0 || poll_limit == 0 ||
        delay_ticks == 0)
        return SD_PIO_INVALID_ARGUMENT;
    int result = FM_SDProtocol_checkRange(card, lba, sector_count);
    if (result != SD_PIO_OK) return result;
    result = sd_pio_read(host_base, card->ocr_ccs, lba, sector_count,
                             buffer, poll_limit, response0, error_status);
    if (result != SD_PIO_OK) return result;
    return sd_card_wait_ready(host_base, card, poll_limit, delay_ticks,
                                  delay_context);
}

int sd_card_write_blocks(uintptr_t host_base,
                             const struct sd_card *card, uint32_t lba,
                             uint32_t sector_count, const uint8_t *buffer,
                             uint32_t poll_limit, sd_wait_fn delay_ticks,
                             void *delay_context, uint32_t *response0,
                             uint16_t *error_status)
{
    if (host_base == 0 || card == 0 || card->rca == 0 || poll_limit == 0 ||
        delay_ticks == 0)
        return SD_PIO_INVALID_ARGUMENT;
    int result = FM_SDProtocol_checkRange(card, lba, sector_count);
    if (result != SD_PIO_OK) return result;
    result = sd_pio_write(host_base, card->ocr_ccs, lba, sector_count,
                              buffer, poll_limit, response0, error_status);
    if (result != SD_PIO_OK) return result;
    return sd_card_wait_ready(host_base, card, poll_limit, delay_ticks,
                                  delay_context);
}

#ifndef FM_SD_IDENTIFY_H
#define FM_SD_IDENTIFY_H
#include "fm_sd_protocol.h"
#include "fm_sd_session.h"

/* The command transport owns polling and register observation. Identification
 * tracks the replies, including the one retry when CMD55 reports a CMD8 CRC
 * error. Resetting the command lines after a timeout is a transport operation. */
typedef int (*FM_SDCommand)(uintptr_t transport, uint32_t request, uint32_t argument,
                            uint32_t *response, uint32_t words, uint32_t limit,
                            uint16_t *error, struct sd_command_observation *observation);

#define FM_SD_SDHCI_ERROR_COMMAND_TIMEOUT 0x0001u
#define FM_SD_OCR_VOLTAGE_MASK 0x00ffff00u
/* HCS only. The library never issues CMD11, so it does not request 1.8 V
 * signaling (S18R) and does not set XPC. */
#define FM_SD_OCR_SD_V2_REQUEST 0x40000000u
#define FM_SD_OCR_SD_V1_REQUEST 0x00000000u
#define FM_SD_OCR_MINIMUM_VOLTAGE_WINDOW (1u << 21)
#define FM_SD_R1_ILLEGAL_COMMAND (1u << 22)
#define FM_SD_R1_COM_CRC_ERROR (1u << 23)
/* As in Linux mmc_app_cmd, CMD55 does not fail on the bits that report the
 * previous command (ILLEGAL_COMMAND, COM_CRC_ERROR). */
#define FM_SD_R1_APP_ERROR_MASK \
    (FM_SD_R1_ERROR_MASK & ~(FM_SD_R1_ILLEGAL_COMMAND | FM_SD_R1_COM_CRC_ERROR))
#define FM_SD_R1_READY_FOR_DATA (1u << 8)
#define FM_SD_R6_ERROR_MASK 0x0000e000u
#define FM_SD_CARD_STATUS_ATTEMPTS 0x32u

static inline int FM_SDProtocol_command(FM_SDCommand issue, uintptr_t transport, uint32_t request, uint32_t argument,
                   uint32_t response[4], uint32_t response_words,
                   uint32_t poll_limit, uint16_t *error_status)
{
    return issue(transport, request, argument, response,
                          response_words, poll_limit, error_status, 0);
}

/* Keep one copy of the paired commands for the probe and retry loop. */
static int FM_SDProtocol_command_app_r1(FM_SDCommand issue, uintptr_t transport, uint32_t argument,
                          uint32_t poll_limit, uint32_t *response,
                          uint16_t *error_status, uint32_t *timeout_stage,
                          struct sd_command_observation *observation,
                          uint32_t *cmd55_response)
{
    uint32_t response_words[4] = {0, 0, 0, 0};
    int result = FM_SDProtocol_command(issue, transport, FM_SD_CMD55, 0, response_words, 1,
                         poll_limit, error_status);
    if (timeout_stage != 0 &&
        (result == SD_PIO_TIMEOUT ||
         (result == SD_PIO_CONTROLLER_ERROR &&
          (*error_status & FM_SD_SDHCI_ERROR_COMMAND_TIMEOUT) != 0)))
        *timeout_stage = SD_CARD_STAGE_OCR_CMD55_TIMEOUT;
    if (result != SD_PIO_OK) return result;
    if (cmd55_response != 0) *cmd55_response = response_words[0];
    if ((response_words[0] & FM_SD_R1_APP_ERROR_MASK) != 0)
        return SD_PIO_CARD_ERROR;

    result = issue(transport, FM_SD_ACMD41, argument, response_words, 1,
                        poll_limit, error_status, observation);
    if (timeout_stage != 0 &&
        (result == SD_PIO_TIMEOUT ||
         (result == SD_PIO_CONTROLLER_ERROR &&
          (*error_status & FM_SD_SDHCI_ERROR_COMMAND_TIMEOUT) != 0)))
        *timeout_stage = SD_CARD_STAGE_OCR_ACMD41_TIMEOUT;
    if (result == SD_PIO_OK) *response = response_words[0];
    return result;
}

static inline int FM_SDProtocol_command_app(FM_SDCommand issue, uintptr_t transport, uint32_t argument,
                       uint32_t poll_limit, uint32_t *response,
                       uint16_t *error_status)
{
    return FM_SDProtocol_command_app_r1(issue, transport, argument, poll_limit, response,
                          error_status, 0, 0, 0);
}

static int FM_SDProtocol_wait_for_ocr_ready(FM_SDCommand issue, uintptr_t transport, uint32_t ocr_request,
                              uint32_t poll_limit,
                              sd_wait_fn delay_ticks,
                              void *delay_context, uint32_t *ocr,
                              uint32_t *stage,
                              struct sd_card_ocr_trace *ocr_trace)
{
    uint32_t first_response = 0;
    int any_nonzero = 0;
    int changed = 0;
    for (uint32_t attempt = 0; attempt < FM_SD_ACMD41_ATTEMPTS; ++attempt) {
        uint32_t response = 0;
        uint32_t cmd55_response = 0;
        uint16_t error_status = 0;
        struct sd_command_observation observation = {0};
        int result = FM_SDProtocol_command_app_r1(issue, transport, ocr_request, poll_limit,
                                    &response, &error_status, stage,
                                    ocr_trace == 0 ? 0 : &observation,
                                    ocr_trace == 0 ? 0 : &cmd55_response);
        if (result != SD_PIO_OK) return result;
        if (ocr_trace != 0) {
            if (attempt == 0) {
                ocr_trace->first_ocr = response;
                ocr_trace->first_ocr_before_ack = observation.response_before_ack;
                ocr_trace->first_cmd55 = cmd55_response;
                ocr_trace->first_present_state = observation.present_state;
                ocr_trace->first_normal_status = observation.normal_status;
            }
            ocr_trace->last_ocr = response;
            ocr_trace->last_ocr_before_ack = observation.response_before_ack;
            ocr_trace->last_cmd55 = cmd55_response;
            ocr_trace->last_present_state = observation.present_state;
            ocr_trace->last_normal_status = observation.normal_status;
        }
        if ((response & FM_SD_OCR_READY) != 0) {
            *ocr = response;
            return SD_PIO_OK;
        }
        if (attempt == 0) first_response = response;
        else if (response != first_response) changed = 1;
        if (response != 0) any_nonzero = 1;
        if (attempt + 1u != FM_SD_ACMD41_ATTEMPTS)
            delay_ticks(delay_context, 10);
    }

    if (stage != 0)
        *stage = changed ? SD_CARD_STAGE_OCR_CHANGING :
                 any_nonzero ? SD_CARD_STAGE_OCR_CONSTANT : SD_CARD_STAGE_OCR_ZERO;
    return SD_PIO_TIMEOUT;
}

static inline int FM_SDProtocol_checkRange(const struct sd_card *card, uint32_t lba,
                            uint32_t sector_count)
{
    if (card == 0 || sector_count == 0 || lba >= card->sector_count ||
        (uint64_t)sector_count > card->sector_count - lba)
        return SD_PIO_ADDRESS_RANGE;
    return SD_PIO_OK;
}
#endif

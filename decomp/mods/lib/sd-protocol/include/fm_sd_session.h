#ifndef FM_SD_SESSION_H
#define FM_SD_SESSION_H

#include <stdint.h>

typedef void (*sd_wait_fn)(void *context, uint32_t value);

enum sd_pio_result {
    SD_PIO_OK = 0,
    SD_PIO_INVALID_ARGUMENT = -1,
    SD_PIO_ADDRESS_RANGE = -2,
    SD_PIO_TIMEOUT = -3,
    SD_PIO_CONTROLLER_ERROR = -4,
    SD_PIO_CARD_ERROR = -5,
};

struct sd_command_observation {
    uint16_t normal_status;
    uint16_t error_status;
    uint32_t response_before_ack;
    uint32_t present_state;
};

enum sd_card_initialization_stage {
    SD_CARD_STAGE_OCR_CMD55_TIMEOUT = 12,
    SD_CARD_STAGE_OCR_ACMD41_TIMEOUT = 13,
    SD_CARD_STAGE_OCR_ZERO = 14,
    SD_CARD_STAGE_OCR_CONSTANT = 15,
    SD_CARD_STAGE_OCR_CHANGING = 16,
};

struct sd_card {
    uint32_t ocr;
    uint16_t rca;
    uint8_t ocr_ccs;
    uint8_t v2_compatible;
    uint64_t capacity_bytes;
    uint64_t sector_count;
};

struct sd_card_ocr_trace {
    uint32_t probe_ocr;
    uint32_t retry_argument;
    uint32_t first_ocr;
    uint32_t last_ocr;
    uint32_t first_ocr_before_ack;
    uint32_t last_ocr_before_ack;
    uint32_t first_cmd55;
    uint32_t last_cmd55;
    uint32_t first_present_state;
    uint32_t last_present_state;
    uint16_t first_normal_status;
    uint16_t last_normal_status;
};

#endif

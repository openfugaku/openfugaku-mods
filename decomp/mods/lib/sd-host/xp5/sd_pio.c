#include "sd_pio.h"
#include "fm_word_access.h"

#define SDHCI_BLOCK_SIZE_COUNT 0x04u
#define SDHCI_DMA_ADDRESS 0x00u
#define SDHCI_ARGUMENT_LOW 0x08u
#define SDHCI_ARGUMENT_HIGH 0x0au
#define SDHCI_TRANSFER_MODE_COMMAND 0x0cu
#define SDHCI_RESPONSE0 0x10u
#define SDHCI_DATA 0x20u
#define SDHCI_PRESENT_STATE 0x24u
#define SDHCI_HOST_CONTROL 0x28u
#define SDHCI_NORMAL_STATUS 0x30u
#define SDHCI_ERROR_STATUS 0x32u
#define SDHCI_INTERRUPT_ENABLE 0x34u
#define SDHCI_ERROR_ENABLE 0x36u
#define SDHCI_INTERRUPT_SIGNAL_ENABLE 0x38u
#define SDHCI_ERROR_SIGNAL_ENABLE 0x3au

#define PRESENT_COMMAND_INHIBIT (1u << 0)
#define PRESENT_DATA_INHIBIT (1u << 1)
#define PRESENT_WRITE_AVAILABLE (1u << 10)
#define PRESENT_READ_AVAILABLE (1u << 11)

#define STATUS_COMMAND_COMPLETE (1u << 0)
#define STATUS_TRANSFER_COMPLETE (1u << 1)
#define STATUS_ERROR (1u << 15)
#define R1_TRANSFER_ERROR_MASK 0x7ff98008u
#define COMMAND_INTERRUPT_MASK 0xee01u
#define READ_PIO_INTERRUPT_MASK 0xee23u
#define WRITE_PIO_INTERRUPT_MASK 0xee13u
#define ERROR_SIGNAL_MASK 0x17ffu
#define HOST_CONTROL_DMA_MASK 0x0018u
#define SD_BLOCK_SIZE_BOUNDARY_512_KIB 0x7000u

#define READ_PIO_REQUEST 0x123a0036u
#define WRITE_PIO_REQUEST 0x193a0026u
#define SD_BLOCK_SIZE 512u
#define WORDS_PER_BLOCK (SD_BLOCK_SIZE / sizeof(uint32_t))

static volatile uint16_t *reg16(uintptr_t base, uint32_t offset)
{
    return (volatile uint16_t *)(base + offset);
}

static volatile uint32_t *reg32(uintptr_t base, uint32_t offset)
{
    return (volatile uint32_t *)(base + offset);
}

static void configure_interrupts(uintptr_t base, uint16_t mask)
{
    *reg16(base, SDHCI_NORMAL_STATUS) = 0xffffu;
    *reg16(base, SDHCI_ERROR_STATUS) = 0xffffu;
    *reg16(base, SDHCI_INTERRUPT_ENABLE) = mask;
    *reg16(base, SDHCI_ERROR_ENABLE) = 0xffffu;
    *reg16(base, SDHCI_INTERRUPT_SIGNAL_ENABLE) = mask;
    *reg16(base, SDHCI_ERROR_SIGNAL_ENABLE) = ERROR_SIGNAL_MASK;
}

static int poll_interrupt(uintptr_t base, uint16_t wanted,
                          uint32_t poll_limit, uint32_t *response0,
                          uint16_t *error_status,
                          struct sd_command_observation *observation)
{
    while (poll_limit-- != 0) {
        uint16_t status = *reg16(base, SDHCI_NORMAL_STATUS);

        if (observation != 0) observation->normal_status = status;

        if ((status & STATUS_ERROR) != 0) {
            uint16_t errors = *reg16(base, SDHCI_ERROR_STATUS);
            if (observation != 0) observation->error_status = errors;
            *reg16(base, SDHCI_ERROR_STATUS) = errors;
            *reg16(base, SDHCI_NORMAL_STATUS) = status;
            if (error_status != 0) *error_status = errors;
            return SD_PIO_CONTROLLER_ERROR;
        }
        if ((status & wanted) != 0) {
            if (wanted == STATUS_COMMAND_COMPLETE && observation != 0) {
                observation->response_before_ack = *reg32(base, SDHCI_RESPONSE0);
                observation->present_state = *reg32(base, SDHCI_PRESENT_STATE);
            }
            *reg16(base, SDHCI_NORMAL_STATUS) =
                wanted == STATUS_COMMAND_COMPLETE ? STATUS_COMMAND_COMPLETE : status;
            if (wanted == STATUS_COMMAND_COMPLETE && response0 != 0)
                *response0 = *reg32(base, SDHCI_RESPONSE0);
            return SD_PIO_OK;
        }
    }

    return SD_PIO_TIMEOUT;
}

static int poll_present_state(uintptr_t base, uint32_t mask,
                              uint32_t expected, uint32_t poll_limit,
                              uint16_t *error_status)
{
    while (poll_limit-- != 0) {
        uint16_t status = *reg16(base, SDHCI_NORMAL_STATUS);

        if ((status & STATUS_ERROR) != 0) {
            uint16_t errors = *reg16(base, SDHCI_ERROR_STATUS);
            *reg16(base, SDHCI_ERROR_STATUS) = errors;
            *reg16(base, SDHCI_NORMAL_STATUS) = status;
            if (error_status != 0) *error_status = errors;
            return SD_PIO_CONTROLLER_ERROR;
        }
        if ((*reg32(base, SDHCI_PRESENT_STATE) & mask) == expected)
            return SD_PIO_OK;
    }

    return SD_PIO_TIMEOUT;
}

int sd_command(uintptr_t host_base, uint32_t request_word,
                   uint32_t argument, uint32_t *response,
                   uint32_t response_words, uint32_t poll_limit,
                   uint16_t *error_status,
                   struct sd_command_observation *observation)
{
    uint32_t response0 = 0;
    int result;

    if (host_base == 0 || poll_limit == 0 || response_words > 4 ||
        (request_word & 0xffffu) != 0 ||
        (response_words != 0 && response == 0))
        return SD_PIO_INVALID_ARGUMENT;
    if (error_status != 0) *error_status = 0;
    if (observation != 0) {
        observation->normal_status = 0;
        observation->error_status = 0;
        observation->response_before_ack = 0;
        observation->present_state = 0;
    }
    if (response != 0) {
        for (uint32_t i = 0; i < response_words; ++i) response[i] = 0;
    }

    result = poll_present_state(
        host_base, PRESENT_COMMAND_INHIBIT | PRESENT_DATA_INHIBIT, 0,
        poll_limit, error_status);
    if (result != SD_PIO_OK) return result;

    configure_interrupts(host_base, COMMAND_INTERRUPT_MASK);

    *reg16(host_base, SDHCI_ARGUMENT_LOW) = (uint16_t)argument;
    *reg16(host_base, SDHCI_ARGUMENT_HIGH) = (uint16_t)(argument >> 16);
    *reg32(host_base, SDHCI_TRANSFER_MODE_COMMAND) = request_word;

    result = poll_interrupt(host_base, STATUS_COMMAND_COMPLETE, poll_limit,
                            response_words == 0 ? 0 : &response0,
                            error_status, observation);
    if (result != SD_PIO_OK) return result;

    if (response_words != 0) response[0] = response0;
    for (uint32_t i = 1; i < response_words; ++i)
        response[i] = *reg32(host_base, SDHCI_RESPONSE0 + i * sizeof(uint32_t));

    return SD_PIO_OK;
}

static int transfer_blocks(uintptr_t host_base, uint32_t ocr_ccs,
                           uint32_t lba, uint32_t sector_count,
                           const uint8_t *write_buffer,
                           uint8_t *read_buffer, uint32_t poll_limit,
                           uint32_t *response0, uint16_t *error_status)
{
    int write_to_card = write_buffer != 0;
    uint32_t command_argument;
    uint32_t request;
    uint32_t present_ready;
    uint32_t command_response = 0;
    uint32_t last_lba;
    int result;

    if (host_base == 0 || ocr_ccs > 1 ||
        (write_buffer == 0 && read_buffer == 0) ||
        (write_buffer != 0 && read_buffer != 0) || poll_limit == 0 ||
        sector_count == 0 || sector_count > 0xffffu)
        return SD_PIO_INVALID_ARGUMENT;
    last_lba = lba + sector_count - 1u;
    if (last_lba < lba ||
        (ocr_ccs == 0 && last_lba > (UINT32_MAX >> 9)))
        return SD_PIO_ADDRESS_RANGE;

    command_argument = ocr_ccs != 0 ? lba : lba << 9;
    request = write_to_card ? WRITE_PIO_REQUEST : READ_PIO_REQUEST;
    present_ready = write_to_card ? PRESENT_WRITE_AVAILABLE
                                  : PRESENT_READ_AVAILABLE;
    if (response0 != 0) *response0 = 0;
    if (error_status != 0) *error_status = 0;

    result = poll_present_state(
        host_base, PRESENT_COMMAND_INHIBIT | PRESENT_DATA_INHIBIT, 0,
        poll_limit, error_status);
    if (result != SD_PIO_OK) return result;

    /* Clear stale W1C status before starting this request. */
    configure_interrupts(host_base, write_to_card ? WRITE_PIO_INTERRUPT_MASK
                                                  : READ_PIO_INTERRUPT_MASK);

    *reg32(host_base, SDHCI_DMA_ADDRESS) = 0;
    uint16_t host_control = *reg16(host_base, SDHCI_HOST_CONTROL);
    *reg16(host_base, SDHCI_HOST_CONTROL) =
        (uint16_t)(host_control & (uint16_t)~HOST_CONTROL_DMA_MASK);
    *reg16(host_base, SDHCI_BLOCK_SIZE_COUNT) =
        (uint16_t)((*reg16(host_base, SDHCI_BLOCK_SIZE_COUNT) & 0xf000u) |
                   SD_BLOCK_SIZE_BOUNDARY_512_KIB | SD_BLOCK_SIZE);
    *reg16(host_base, SDHCI_BLOCK_SIZE_COUNT + 2u) = (uint16_t)sector_count;
    *reg16(host_base, SDHCI_ARGUMENT_LOW) = (uint16_t)command_argument;
    *reg16(host_base, SDHCI_ARGUMENT_HIGH) =
        (uint16_t)(command_argument >> 16);
    *reg32(host_base, SDHCI_TRANSFER_MODE_COMMAND) = request;

    result = poll_interrupt(host_base, STATUS_COMMAND_COMPLETE, poll_limit,
                            &command_response, error_status, 0);
    if (result != SD_PIO_OK) return result;
    if (response0 != 0) *response0 = command_response;
    if ((command_response & R1_TRANSFER_ERROR_MASK) != 0)
        return SD_PIO_CARD_ERROR;

    for (uint32_t sector = 0; sector < sector_count; ++sector) {
        const uint8_t *source_sector =
            write_buffer == 0 ? 0 : write_buffer + sector * SD_BLOCK_SIZE;
        uint8_t *destination_sector =
            read_buffer == 0 ? 0 : read_buffer + sector * SD_BLOCK_SIZE;

        result = poll_present_state(host_base, present_ready, present_ready,
                                    poll_limit, error_status);
        if (result != SD_PIO_OK) return result;

        if (!write_to_card && ((uintptr_t)destination_sector & 7u) == 0) {
            /* One 64-bit store per two data words: with the MMU off every
             * store is a separate uncached access. */
            volatile uint64_t *words = (volatile uint64_t *)destination_sector;
            for (uint32_t n = 0; n < WORDS_PER_BLOCK / 2u; ++n) {
                uint64_t low = *reg32(host_base, SDHCI_DATA);
                uint64_t high = *reg32(host_base, SDHCI_DATA);
                words[n] = low | high << 32;
            }
            continue;
        }
        for (uint32_t word_index = 0; word_index < WORDS_PER_BLOCK;
             ++word_index) {
            uint32_t byte_offset = word_index * sizeof(uint32_t);

            if (write_to_card) {
                *reg32(host_base, SDHCI_DATA) =
                    FM_readLe32(source_sector + byte_offset);
            } else {
                FM_writeLe32(destination_sector + byte_offset,
                           *reg32(host_base, SDHCI_DATA));
            }
        }
    }

    result = poll_interrupt(host_base, STATUS_TRANSFER_COMPLETE, poll_limit,
                            0, error_status, 0);
    if (result != SD_PIO_OK) return result;

    return SD_PIO_OK;
}

#ifdef MARBLE_SD_SPEED
/* ---- Speed options (XP5 speed loader) ------------------------------------------------------
 * Ported from the X-M5 1.30 SD boot: SDMA with the stock
 * request word 0x123a0037 and a 512 KiB boundary re-arm, and the CMD6 switch-function read.
 * The SDMA system address is the standard SDHCI register at host + 0x00, the same register
 * transfer_blocks clears for PIO. On the X-H2 that the self-test, not a register map, proves. */
#include "x70_checksum.h"
#define SDHCI_RESET16 0x2eu
#define STATUS_DMA (1u << 3)
#define DMA_INTERRUPT_MASK 0xee0bu
#define DMA_BOUNDARY 0x80000u
#define READ_DMA_MULTI 0x123a0037u   /* CMD18, auto CMD12, multi, read, block count, DMA */
#define READ_DMA_SINGLE 0x113a0011u  /* CMD17, read, DMA */
#define STOP_REQUEST 0x0cdb0000u     /* CMD12, R1b, abort */
#define SWITCH_REQUEST 0x063a0010u   /* CMD6, R1, data, read (single block; the X-T3 fast read word) */

volatile uint32_t sd_dma_mode;       /* 0 off, 1 on + untested, 2 verified, 3 failed (PIO) */
volatile uint64_t sd_dma_lo, sd_dma_hi;
volatile uint32_t sd_dma_why, sd_dma_err, sd_dma_caps;

static void dma_reset_lines(uintptr_t base, uint32_t poll_limit)
{
    uint16_t v = *reg16(base, SDHCI_RESET16);
    *reg16(base, SDHCI_RESET16) = (uint16_t)((v & 0xf8ffu) | 0x0600u);  /* CMD + DAT line */
    while (poll_limit-- != 0 && (*reg16(base, SDHCI_RESET16) & 0x0600u) != 0) {}
    *reg16(base, SDHCI_NORMAL_STATUS) = 0xffffu;
    *reg16(base, SDHCI_ERROR_STATUS) = 0xffffu;
}

static int dma_read(uintptr_t base, uint32_t ocr_ccs, uint32_t lba, uint32_t count,
                    uint8_t *buffer, uint32_t poll_limit, uint32_t *response0,
                    uint16_t *error_status, int single)
{
    uint32_t argument = ocr_ccs != 0 ? lba : lba << 9;
    uint32_t address = (uint32_t)(uintptr_t)buffer;
    uint32_t wait = poll_limit > (UINT32_MAX >> 6) ? UINT32_MAX : poll_limit << 6;
    uint32_t response = 0;
    uint16_t errors = 0;
    int result = poll_present_state(base, PRESENT_COMMAND_INHIBIT | PRESENT_DATA_INHIBIT, 0,
                                    poll_limit, &errors);
    if (result != SD_PIO_OK) goto fail;
    configure_interrupts(base, DMA_INTERRUPT_MASK);
    *reg32(base, SDHCI_DMA_ADDRESS) = address;
    uint16_t host_control = *reg16(base, SDHCI_HOST_CONTROL);
    *reg16(base, SDHCI_HOST_CONTROL) = (uint16_t)(host_control & (uint16_t)~HOST_CONTROL_DMA_MASK);
    *reg16(base, SDHCI_BLOCK_SIZE_COUNT) =
        (uint16_t)((*reg16(base, SDHCI_BLOCK_SIZE_COUNT) & 0xf000u) |
                   SD_BLOCK_SIZE_BOUNDARY_512_KIB | SD_BLOCK_SIZE);
    *reg16(base, SDHCI_BLOCK_SIZE_COUNT + 2u) = (uint16_t)(single ? 1u : count);
    *reg16(base, SDHCI_ARGUMENT_LOW) = (uint16_t)argument;
    *reg16(base, SDHCI_ARGUMENT_HIGH) = (uint16_t)(argument >> 16);
    *reg32(base, SDHCI_TRANSFER_MODE_COMMAND) = single ? READ_DMA_SINGLE : READ_DMA_MULTI;
    result = poll_interrupt(base, STATUS_COMMAND_COMPLETE, poll_limit, &response, &errors, 0);
    if (result != SD_PIO_OK) goto fail;
    if (response0 != 0) *response0 = response;
    if ((response & R1_TRANSFER_ERROR_MASK) != 0) { result = SD_PIO_CARD_ERROR; goto fail; }
    for (;;) {
        uint32_t left = wait;
        uint16_t status;
        for (;;) {
            status = *reg16(base, SDHCI_NORMAL_STATUS);
            if ((status & (STATUS_ERROR | STATUS_TRANSFER_COMPLETE | STATUS_DMA)) != 0) break;
            if (--left == 0) { result = SD_PIO_TIMEOUT; goto fail; }
        }
        if ((status & STATUS_ERROR) != 0) {
            errors = *reg16(base, SDHCI_ERROR_STATUS);
            result = SD_PIO_CONTROLLER_ERROR;
            goto fail;
        }
        if ((status & STATUS_TRANSFER_COMPLETE) != 0) {
            *reg16(base, SDHCI_NORMAL_STATUS) = status;
            break;
        }
        *reg16(base, SDHCI_NORMAL_STATUS) = STATUS_DMA;
        address = (address & ~(DMA_BOUNDARY - 1u)) + DMA_BOUNDARY;
        *reg32(base, SDHCI_DMA_ADDRESS) = address;
    }
    __asm__ volatile("dsb sy" : : : "memory");
    return SD_PIO_OK;
fail:
    if (error_status != 0) *error_status = errors;
    dma_reset_lines(base, poll_limit);
    return result;
}

int sd_pio_switch_function(uintptr_t host_base, uint32_t argument, uint32_t status[16],
                           uint32_t poll_limit)
{
    uint32_t response = 0;
    uint16_t error = 0;
    if (host_base == 0 || status == 0 || poll_limit == 0) return SD_PIO_INVALID_ARGUMENT;
    int result = poll_present_state(host_base, PRESENT_COMMAND_INHIBIT | PRESENT_DATA_INHIBIT,
                                    0, poll_limit, &error);
    if (result != SD_PIO_OK) return result;
    configure_interrupts(host_base, READ_PIO_INTERRUPT_MASK);
    *reg32(host_base, SDHCI_DMA_ADDRESS) = 0;
    uint16_t host_control = *reg16(host_base, SDHCI_HOST_CONTROL);
    *reg16(host_base, SDHCI_HOST_CONTROL) = (uint16_t)(host_control & (uint16_t)~HOST_CONTROL_DMA_MASK);
    *reg16(host_base, SDHCI_BLOCK_SIZE_COUNT) =
        (uint16_t)((*reg16(host_base, SDHCI_BLOCK_SIZE_COUNT) & 0xf000u) | 64u);
    *reg16(host_base, SDHCI_BLOCK_SIZE_COUNT + 2u) = 1u;
    *reg16(host_base, SDHCI_ARGUMENT_LOW) = (uint16_t)argument;
    *reg16(host_base, SDHCI_ARGUMENT_HIGH) = (uint16_t)(argument >> 16);
    *reg32(host_base, SDHCI_TRANSFER_MODE_COMMAND) = SWITCH_REQUEST;
    result = poll_interrupt(host_base, STATUS_COMMAND_COMPLETE, poll_limit, &response, &error, 0);
    if (result != SD_PIO_OK) return result;
    if ((response & R1_TRANSFER_ERROR_MASK) != 0) return SD_PIO_CARD_ERROR;
    result = poll_present_state(host_base, PRESENT_READ_AVAILABLE, PRESENT_READ_AVAILABLE,
                                poll_limit, &error);
    if (result != SD_PIO_OK) return result;
    for (uint32_t n = 0; n < 16; ++n) status[n] = *reg32(host_base, SDHCI_DATA);
    return poll_interrupt(host_base, STATUS_TRANSFER_COMPLETE, poll_limit, 0, &error, 0);
}
#endif

int sd_pio_read(uintptr_t host_base, uint32_t ocr_ccs,
                    uint32_t lba, uint32_t sector_count, uint8_t *buffer,
                    uint32_t poll_limit, uint32_t *response0,
                    uint16_t *error_status)
{
#ifdef MARBLE_SD_SPEED
    uint64_t at = (uintptr_t)buffer, end = at + (uint64_t)sector_count * SD_BLOCK_SIZE;
    if ((sd_dma_mode == 1u || sd_dma_mode == 2u) && (at & 3u) == 0 && at >= sd_dma_lo
            && end <= sd_dma_hi && end <= 0x100000000ull && sector_count != 0
            && sector_count <= 0xffffu) {
        if (sd_dma_mode == 1u) {
            /* Self-test: PIO and SDMA must agree on the first sector (the buffer is pre-filled
             * with a pattern, so an SDMA that wrote elsewhere or nothing fails the check). The
             * capabilities register is not read: its X-H2 value is unknown, and the test is
             * the proof either way. */
            int ok = 1;
            {
                int r = transfer_blocks(host_base, ocr_ccs, lba, 1, 0, buffer, poll_limit,
                                        response0, error_status);
                if (r != SD_PIO_OK) {
                    sd_dma_why = 2u | ((uint32_t)(uint16_t)r << 8);
                    sd_dma_mode = 3u;
                    return r;
                }
                uint32_t want = x70_crc32(buffer, SD_BLOCK_SIZE);
                for (uint32_t i = 0; i < SD_BLOCK_SIZE; i += 4)
                    *(volatile uint32_t *)(buffer + i) = 0xa5a5a5a5u ^ i;
                uint16_t e = 0;
                r = dma_read(host_base, ocr_ccs, lba, 1, buffer, poll_limit, 0, &e, 1);
                if (r != SD_PIO_OK) { ok = 0; sd_dma_why = 3u | ((uint32_t)(uint16_t)r << 8); sd_dma_err = e; }
                else if (x70_crc32(buffer, SD_BLOCK_SIZE) != want) {
                    ok = 0; sd_dma_why = 4u; sd_dma_err = *(volatile uint32_t *)buffer;
                } else sd_dma_why = 0x80u;
            }
            sd_dma_mode = ok ? 2u : 3u;
        }
        if (sd_dma_mode == 2u) {
            int r = dma_read(host_base, ocr_ccs, lba, sector_count, buffer, poll_limit,
                             response0, error_status, 0);
            if (r == SD_PIO_OK) return r;
            sd_dma_why = 5u | ((uint32_t)(uint16_t)r << 8);
            if (error_status != 0) sd_dma_err = *error_status;
            sd_dma_mode = 3u;  /* PIO from here on; stop the card's multi-block read first */
            uint32_t response = 0;
            uint16_t errors = 0;
            (void)sd_command(host_base, STOP_REQUEST, 0, &response, 1, poll_limit, &errors, 0);
        }
    }
#endif
    return transfer_blocks(host_base, ocr_ccs, lba, sector_count, 0, buffer,
                           poll_limit, response0, error_status);
}

int sd_pio_write(uintptr_t host_base, uint32_t ocr_ccs,
                     uint32_t lba, uint32_t sector_count,
                     const uint8_t *buffer, uint32_t poll_limit,
                     uint32_t *response0, uint16_t *error_status)
{
    return transfer_blocks(host_base, ocr_ccs, lba, sector_count, buffer, 0,
                           poll_limit, response0, error_status);
}

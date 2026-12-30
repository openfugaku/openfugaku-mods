#ifndef FM_SD_PROTOCOL_H
#define FM_SD_PROTOCOL_H
#include <stdint.h>

/* SDHCI encodings include the required response type and CRC checks. */
#define FM_SD_CMD0 0x00000000u
#define FM_SD_CMD2 0x02090000u
#define FM_SD_CMD3 0x031a0000u
#define FM_SD_CMD7 0x071b0000u
#define FM_SD_CMD8 0x081a0000u
#define FM_SD_CMD9 0x09090000u
#define FM_SD_CMD13 0x0d1a0000u
#define FM_SD_CMD16 0x101a0000u
#define FM_SD_CMD55 0x371a0000u
#define FM_SD_ACMD6 0x061a0000u
#define FM_SD_ACMD41 0x29020000u
#define FM_SD_R1_ERROR_MASK (((uint32_t)0x7ff98u << 12) | 8u)
#define FM_SD_OCR_READY (1u << 31)
#define FM_SD_OCR_HIGH_CAPACITY (1u << 30)
#define FM_SD_OCR_VOLTAGE (((uint32_t)0x40ffu << 16) | 0x8000u)
#define FM_SD_ACMD41_ATTEMPTS 300u

/* Each exchange includes any transport-specific delay and progress report.
 * A null response asks the controller to discard the response registers. */
typedef int (*FM_SDExchange)(void *context, uint32_t request, uint32_t argument, uint32_t *response);

/* Cold SDHC/SDXC negotiation. Return transport errors unchanged. */
static inline int FM_SDProtocol_powerUp(FM_SDExchange send, void *context, int unsupported, int timeout)
{
    uint32_t response = 0;
    int result = send(context, FM_SD_CMD0, 0, 0);
    if (result) return result;
    result = send(context, FM_SD_CMD8, 0x1aau, &response);
    if (result) return result;
    if ((response & 0xfffu) != 0x1aau) return unsupported;
    for (unsigned int n = 0; n < FM_SD_ACMD41_ATTEMPTS; ++n) {
        result = send(context, FM_SD_CMD55, 0, &response);
        if (result) return result;
        result = send(context, FM_SD_ACMD41, FM_SD_OCR_VOLTAGE, &response);
        if (result) return result;
        if (response & FM_SD_OCR_READY)
            return response & FM_SD_OCR_HIGH_CAPACITY ? 0 : unsupported;
    }
    return timeout;
}

/* The early reader has no need for a capacity query. It selects four-bit
 * transfers before setting the block size and checks each R1 response. */
static inline int FM_SDProtocol_selectForRead(FM_SDExchange send, void *context)
{
    uint32_t rca, response;
    int result = send(context, FM_SD_CMD2, 0, 0);
    if (result) return result;
    result = send(context, FM_SD_CMD3, 0, &rca);
    if (result) return result;
    rca &= 0xffff0000u;
    if (!rca) return -5;
    result = send(context, FM_SD_CMD7, rca, &response);
    if (result) return result;
    result = send(context, FM_SD_CMD55, rca, &response);
    if (result) return result;
    result = send(context, FM_SD_ACMD6, 2, &response);
    if (result) return result;
    return send(context, FM_SD_CMD16, 512, &response);
}

/* SDHCI returns the CSD without the low CRC byte, least significant
 * register first. Keep the byte count wide for large SDXC media.
 * Return -5 for a malformed or unsupported CSD. */
static inline int FM_SDProtocol_parseCsd(const uint32_t response[4],
                              uint64_t *capacity_bytes)
{
    uint8_t raw[16];
    for (uint32_t i = 0; i < 4; ++i) {
        raw[i * 4u] = (uint8_t)response[i];
        raw[i * 4u + 1u] = (uint8_t)(response[i] >> 8);
        raw[i * 4u + 2u] = (uint8_t)(response[i] >> 16);
        raw[i * 4u + 3u] = (uint8_t)(response[i] >> 24);
    }

    uint32_t structure = raw[14] >> 6;
    if (structure == 0) {
        uint32_t read_block_length = ((raw[2] & 3u) << 2) | (raw[1] >> 6);
        uint32_t size_multiplier = ((raw[5] & 3u) << 1) | (raw[4] >> 7);
        uint32_t block_length;
        if (read_block_length == 0) return -5;
        if (read_block_length > 11)
            block_length = 0x800u;
        else
            block_length = 1u << read_block_length;

        uint32_t card_size = (raw[6] >> 6) | ((uint32_t)raw[7] << 2) |
                             ((uint32_t)(raw[8] & 3u) << 10);
        uint64_t block_count = (uint64_t)(card_size + 1u) <<
                               (size_multiplier + 2u);
        *capacity_bytes = block_count * block_length;
    } else if (structure == 1) {
        uint32_t card_size = (uint32_t)raw[5] |
                             ((uint32_t)raw[6] << 8) |
                             ((uint32_t)(raw[7] & 0x3fu) << 16);
        *capacity_bytes = ((uint64_t)card_size + 1u) * 0x80000u;
    } else {
        return -5;
    }

    if (*capacity_bytes == 0 || (*capacity_bytes & 0x1ffu) != 0)
        return -5;
    return 0;
}

/* The SDMA loader accepts only high capacity and a 32-bit sector count. */
static inline uint32_t FM_SDProtocol_sectors(const uint16_t response[8])
{
    uint32_t words[4];
    uint64_t bytes;
    for (unsigned int i = 0; i < 4; ++i)
        words[i] = response[2 * i] | ((uint32_t)response[2 * i + 1] << 16);
    if ((words[3] >> 22 & 3u) != 1 || FM_SDProtocol_parseCsd(words, &bytes) ||
        (bytes >> 9) > 0xffffffffu)
        return 0;
    return (uint32_t)(bytes >> 9);
}

static inline uint32_t FM_SDProtocol_chunk(uintptr_t destination)
{
    /* One polled transfer must stop before the next 512 KiB boundary. */
    return 1024u - ((destination >> 9) & 1023u);
}

static inline int FM_SDProtocol_retrySlow(int result, int absent, int fast)
{
    return fast && result && result != absent;
}

/* CURRENT_STATE occupies R1 bits 12..9. */
#define FM_SD_TRANSFER_STATE(status) ((((status) >> 9) & 15u) == 4u)

/* CMD9 returns eight halfwords, the other replies occupy two. */
typedef int (*FM_SDResponse)(void *context, uint32_t command, uint32_t argument, uint16_t *response);
static inline int FM_SDProtocol_select(FM_SDResponse send, void *context, uint16_t *rca,
                                       uint32_t *sectors, int invalid, int unsupported)
{
    uint16_t response[8];
    int result = send(context, FM_SD_CMD3, 0, response);
    if (result) return result;
    *rca = response[1];
    if (!*rca) return invalid;
    uint32_t rca_argument = (uint32_t)*rca << 16;
    result = send(context, FM_SD_CMD9, rca_argument, response);
    if (result) return result;
    *sectors = FM_SDProtocol_sectors(response);
    if (!*sectors) return unsupported;
    const uint32_t commands[] = {FM_SD_CMD7, FM_SD_CMD16, FM_SD_CMD55, FM_SD_ACMD6};
    const uint32_t arguments[] = {rca_argument, 512u, rca_argument, 2u};
    for (unsigned int i = 0; i < 4; ++i) {
        result = send(context, commands[i], arguments[i], response);
        if (result) return result;
        uint32_t value = (uint32_t)response[0] | ((uint32_t)response[1] << 16);
        if (commands[i] != FM_SD_CMD55 && (value & FM_SD_R1_ERROR_MASK))
            return invalid;
    }
    return 0;
}
#endif

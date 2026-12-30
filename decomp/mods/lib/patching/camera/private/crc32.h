#ifndef FM_BOOT_PATCH_CRC32_H
#define FM_BOOT_PATCH_CRC32_H

#include <stdint.h>

/* IEEE CRC-32 as zlib computes it: the digest that stands in for a run's
 * stock bytes when they are longer than one instruction. Bitwise, so the
 * resident part carries no table; the whole-file check in boot_patch.c uses
 * a table instead. */
static inline uint32_t fm_boot_patch_crc32(const uint8_t *bytes, uint32_t size)
{
    uint32_t value = 0xFFFFFFFFu;
    uint32_t index;
    uint32_t bit;
    for (index = 0; index < size; index++) {
        value ^= bytes[index];
        for (bit = 0; bit < 8; bit++)
            value = (value >> 1) ^ (0xEDB88320u & (0u - (value & 1u)));
    }
    return value ^ 0xFFFFFFFFu;
}

#endif

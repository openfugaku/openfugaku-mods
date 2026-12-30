#ifndef X70_CHECKSUM_H
#define X70_CHECKSUM_H
#include <stdint.h>

/* Start with 0; pass the returned CRC to continue over another chunk. */
unsigned int x70_crc32_update(unsigned int previous, const void *data, unsigned int size);
unsigned int x70_crc32(const void *data, unsigned int size);

/* The same sum with no table, by the CRC32 instructions where the processor has them (AArch64: every
 * Cortex-A53), and by x70_crc32_update elsewhere. */
unsigned int FM_Crc32_updateCpu(unsigned int previous, const void *data, unsigned int size);

/* Caller-owned scratch for bulk CRCs. Prepare once before the first update. */
struct FM_Crc32Table {
    uint32_t slice[4][256];
};

void FM_Crc32_prepare(struct FM_Crc32Table *table);
unsigned int FM_Crc32_updatePrepared(const struct FM_Crc32Table *table, unsigned int previous,
                                    const void *data, unsigned int size);
#endif

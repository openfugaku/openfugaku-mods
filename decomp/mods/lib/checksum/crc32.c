/* CRC32/IEEE reflected polynomial; constants below are arithmetic, not firmware addresses. */
#include "x70_checksum.h"
unsigned int x70_crc32_update(unsigned int previous, const void *data, unsigned int size)
{
    const unsigned char *p = data;
    static const unsigned int table[16] = {0,498536548u,997073096u,651767980u,
        1994146192u,1802195444u,1303535960u,1342533948u,3988292384u,4027552580u,
        3604390888u,3412177804u,2607071920u,2262029012u,2685067896u,3183342108u};
    unsigned int crc = ~previous;
    while (size--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return ~crc;
}

unsigned int x70_crc32(const void *data, unsigned int size)
{
    return x70_crc32_update(0, data, size);
}

unsigned int FM_Crc32_updateCpu(unsigned int previous, const void *data, unsigned int size)
{
#ifdef __aarch64__
    const unsigned char *p = data;
    uint32_t crc = ~previous;
    for (; size && (uintptr_t)p % 8; --size)
        __asm__(".arch_extension crc\n\tcrc32b %w0, %w0, %w1" : "+r"(crc) : "r"((uint32_t)*p++));
    for (; size >= 8; size -= 8, p += 8) {
        uint64_t value;
        __builtin_memcpy(&value, p, sizeof value);
        __asm__(".arch_extension crc\n\tcrc32x %w0, %w0, %x1" : "+r"(crc) : "r"(value));
    }
    for (; size; --size)
        __asm__(".arch_extension crc\n\tcrc32b %w0, %w0, %w1" : "+r"(crc) : "r"((uint32_t)*p++));
    return ~crc;
#else
    return x70_crc32_update(previous, data, size);
#endif
}

void FM_Crc32_prepare(struct FM_Crc32Table *table)
{
    unsigned int byte, bit, slice;
    for (byte = 0; byte < 256; ++byte) {
        uint32_t crc = byte;
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        table->slice[0][byte] = crc;
    }
    /* Each successive slice advances a byte's contribution one position. */
    for (slice = 1; slice < 4; ++slice) {
        for (byte = 0; byte < 256; ++byte) {
            uint32_t crc = table->slice[slice - 1][byte];
            table->slice[slice][byte] = (crc >> 8) ^ table->slice[0][crc & 255u];
        }
    }
}

typedef uint32_t crc_word __attribute__((__may_alias__));

unsigned int FM_Crc32_updatePrepared(const struct FM_Crc32Table *table, unsigned int previous,
                                    const void *data, unsigned int size)
{
    const unsigned char *p = data;
    uint32_t crc = ~previous;
    while (size && (uintptr_t)p % sizeof(crc_word)) {
        crc = (crc >> 8) ^ table->slice[0][(crc ^ *p++) & 255u];
        --size;
    }
    while (size >= sizeof(crc_word)) {
        uint32_t word = *(const crc_word *)p;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        word = __builtin_bswap32(word);
#endif
        crc ^= word;
        crc = table->slice[3][crc & 255u] ^ table->slice[2][(crc >> 8) & 255u] ^
              table->slice[1][(crc >> 16) & 255u] ^ table->slice[0][crc >> 24];
        p += sizeof(crc_word);
        size -= sizeof(crc_word);
    }
    while (size--)
        crc = (crc >> 8) ^ table->slice[0][(crc ^ *p++) & 255u];
    return ~crc;
}

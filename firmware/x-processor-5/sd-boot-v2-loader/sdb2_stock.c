#include "sdb2.h"
#include "x70_checksum.h"

static uint32_t range_crc32(uintptr_t from, uint64_t bytes)
{
    uint32_t chunk[64], crc = 0;
    for (uint64_t done = 0; done < bytes;) {
        uint64_t n = bytes - done < sizeof(chunk) ? bytes - done : sizeof(chunk);
        for (uint64_t i = 0; i < n / 4; ++i) chunk[i] = sdb2_load32(from + done + 4 * i);
        crc = x70_crc32_update(crc, chunk, (unsigned)n);
        done += n;
    }
    return crc;
}

static void copy_words(uintptr_t to, uintptr_t from, uint64_t bytes)
{
    for (uint64_t at = 0; at < bytes; at += 4) sdb2_store32(to + at, sdb2_load32(from + at));
}

static uint32_t branch_link(uintptr_t at, uintptr_t target)
{
    return 0x94000000u | (uint32_t)(((target - at) >> 2) & 0x03ffffffu);
}

int sdb2_copy_stock(const struct sdb2_binding *b, uintptr_t redirect)
{
    /* The ROM's copy of the header, so that setup finds it where a flash start leaves it. */
    copy_words(b->header_copy, b->flash.aperture, SDB2_HEADER_SIZE);
    uint32_t header_crc = range_crc32(b->header_copy, SDB2_HEADER_SIZE);
    /* A second read that differs means the sampling is bad: nothing read is usable. */
    if (header_crc != range_crc32(b->flash.aperture, SDB2_HEADER_SIZE)) return -3;
    int expected = header_crc == b->header_crc32;

    uint64_t room = b->setup_limit - b->setup_base;
    uint64_t size = expected ? b->setup_size : sdb2_load32(b->header_copy + 0x10);
    if (!size || size > room || size & 3) return -4;

    const uint32_t *header = (const uint32_t *)(uintptr_t)b->header_copy;
    uint32_t count = header[5];
    if (count > SDB2_HEADER_OPERATIONS
            || xp5_flash_header(header, count, (uint32_t)b->flash.poll_limit)) return -2;

    uintptr_t source = b->flash.aperture + b->setup_flash_offset;
    copy_words(b->setup_base, source, size);
    uint32_t setup_crc = range_crc32(b->setup_base, size);
    if (setup_crc != range_crc32(source, size)) return -3;

    expected = expected && setup_crc == b->setup_crc32
        && sdb2_load32(b->initializer_call) == b->initializer_call_word;
    if (expected) sdb2_store32(b->initializer_call, branch_link(b->initializer_call, redirect));
    __asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb" : : : "memory");
    return expected ? 0 : 1;
}

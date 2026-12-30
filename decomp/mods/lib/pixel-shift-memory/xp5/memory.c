/* X-E5 1.12: the memory a merge of pixel-shift frames works in.
 *
 * Stock's bank manager
 * (0x014cc5f0) powers and maps the third and fourth memory bank only while
 * a recording mode wants them and unmaps them otherwise; its mask of the
 * banks in use is the word 0x02259aa8 (15 with all four). Both are mapped
 * uncached. Stock's raw stages that touch pixels with the processor switch
 * their buffer to cached with 0x0321d960(1, address, bytes), clean the cache
 * over it (0x015eb190(address, bytes)) and switch back with
 * 0x0321d960(0, ...); the same three calls are made here, in that order.
 * The clean is stock's and not lib/caches', which writes the same lines back
 * and ends at a barrier: stock's then reads a word back from the memory bank
 * the range starts in, so the bytes have reached the bank before the mapping
 * changes or the image hardware reads them.
 * Nothing here loads or stores a pixel. */
#include <stdint.h>
#include "../include/fm_pixel_shift_memory.h"
#include "fm_memory_map.h"
#include "pixel_shift_memory_xp5_target.generated.h"

enum { BANKS_ALL = 0xf, PAGE = 0x1000 };
#define ASK_MOST 0x40000000u /* one question's bytes: a run counts them in 32 bits */

#define WORD32(address) (*(const volatile uint32_t *)(uintptr_t)(address))

typedef int (*mode_fn)(uint32_t cached, uint64_t address, uint64_t bytes);
typedef int (*clean_fn)(uint64_t address, uint64_t bytes);

uint32_t FM_PixelShiftMemory_banksOn(void)
{
    return (WORD32(PIXEL_SHIFT_MEMORY_XP5_PIXEL_SHIFT_MERGE_BANK_MASK) & BANKS_ALL) == BANKS_ALL;
}

uint32_t FM_PixelShiftMemory_span(uint64_t address, uint64_t bytes, uint32_t write)
{
    if (!bytes || address + bytes < address) return 0;
    while (bytes) {
        struct FM_MemoryMapRun run;
        const unsigned int ask = bytes < ASK_MOST ? (unsigned int)bytes : ASK_MOST;
        if (!FM_MemoryMap_describe((const void *)(uintptr_t)address, ask, &run) || !(write ? run.writable : run.readable)) return 0;
        address += run.bytes;
        bytes -= run.bytes;
    }
    return 1;
}

int FM_PixelShiftMemory_cached(uint64_t address, uint64_t bytes, uint32_t on)
{
    uint64_t end = (address + bytes + PAGE - 1u) & ~(uint64_t)(PAGE - 1u);
    address &= ~(uint64_t)(PAGE - 1u);
    if (!bytes || !FM_PixelShiftMemory_banksOn() || !FM_PixelShiftMemory_span(address, end - address, 1)) return -1;
    if (!on)
        (void)((clean_fn)(uintptr_t)PIXEL_SHIFT_MEMORY_XP5_PIXEL_SHIFT_MERGE_CACHE_CLEAN)(address, end - address);
    return ((mode_fn)(uintptr_t)PIXEL_SHIFT_MEMORY_XP5_PIXEL_SHIFT_MERGE_CACHE_MODE)(on != 0, address, end - address);
}

void FM_PixelShiftMemory_clean(uint64_t address, uint64_t bytes)
{
    if (bytes) (void)((clean_fn)(uintptr_t)PIXEL_SHIFT_MEMORY_XP5_PIXEL_SHIFT_MERGE_CACHE_CLEAN)(address, bytes);
}

uint64_t FM_PixelShiftMemory_counter(void)
{
    uint64_t count;
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(count) : : "memory");
    return count;
}

uint32_t FM_PixelShiftMemory_pace(uint32_t steps)
{
    uint64_t from, to, x = 1, a = 1664525, b = 1013904223, left = steps ? steps : 1u;
    __asm__ volatile("isb\n\tmrs %[from], cntvct_el0\n"
                     "1:\tmadd %w[x], %w[x], %w[a], %w[b]\n"
                     "\tsubs %w[left], %w[left], #1\n"
                     "\tb.ne 1b\n"
                     "\tisb\n\tmrs %[to], cntvct_el0"
                     : [from] "=&r"(from), [to] "=&r"(to), [x] "+&r"(x), [left] "+&r"(left)
                     : [a] "r"(a), [b] "r"(b)
                     : "cc");
    return (uint32_t)(to - from);
}

uint64_t FM_PixelShiftMemory_cycles(uint32_t *control)
{
    uint64_t value, enabled;
    __asm__ volatile("mrs %0, pmcr_el0" : "=r"(value));
    if (control) *control = (uint32_t)value;
    __asm__ volatile("mrs %0, pmcntenset_el0" : "=r"(enabled));
    if (!(enabled >> 31 & 1u)) {
        enabled = (uint64_t)1 << 31;
        __asm__ volatile("msr pmcntenset_el0, %0" : : "r"(enabled));
    }
    if (!(value & 1u)) {
        /* E alone: P and C (bits 1, 2) reset counters when written as 1 and read as 0 */
        value = (value & ~(uint64_t)6) | 1u;
        __asm__ volatile("msr pmcr_el0, %0\n\tisb" : : "r"(value));
    }
    __asm__ volatile("isb\n\tmrs %0, pmccntr_el0" : "=r"(value));
    return value;
}

void FM_PixelShiftMemory_text(char *buffer, uint32_t size, uint32_t *used, const char *text)
{
    while (*text && *used + 1u < size) buffer[(*used)++] = *text++;
    buffer[*used] = 0;
}

void FM_PixelShiftMemory_hex(char *buffer, uint32_t size, uint32_t *used, uint64_t value)
{
    char digits[17];
    uint32_t n = 0;
    do {
        digits[n++] = "0123456789ABCDEF"[value & 15u];
        value >>= 4;
    } while (value);
    while (n && *used + 1u < size) buffer[(*used)++] = digits[--n];
    buffer[*used] = 0;
}

void FM_PixelShiftMemory_number(char *buffer, uint32_t size, uint32_t *used, uint64_t value)
{
    char digits[21];
    uint32_t n = 0;
    do {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n && *used + 1u < size) buffer[(*used)++] = digits[--n];
    buffer[*used] = 0;
}

uint32_t FM_PixelShiftMemory_value(const char *text, const char *name, uint64_t *value)
{
    for (; *text; ++text) {
        const char *a = text, *b = name;
        uint64_t v = 0;
        uint32_t digits = 0;
        while (*b && *a == *b) ++a, ++b;
        if (*b || *a != '=') continue;
        for (++a;; ++a, ++digits) {
            uint32_t c = (uint8_t)*a;
            if (c >= '0' && c <= '9') v = v << 4 | (c - '0');
            else if (c >= 'A' && c <= 'F') v = v << 4 | (c - 'A' + 10u);
            else break;
        }
        if (!digits) return 0;
        *value = v;
        return 1;
    }
    return 0;
}

/* Canary words over RAM nobody owns. One word per stride, each holding its
 * own address mixed with a key, so a stray copy of canary bytes from
 * elsewhere is caught as well as any other store. The caller passes the
 * view to write and read through (an uncached alias on a camera) and the
 * addresses the words stand for. */
#ifndef FM_MEMORY_CANARY_H
#define FM_MEMORY_CANARY_H

#include <stdint.h>

#define FM_MEMORY_CANARY_STRIDE 64u
#define FM_MEMORY_CANARY_KEY 0xc3a5965au

struct FM_MemoryCanaryDamage {
    uint32_t words;          /* canary words that no longer hold their value */
    uintptr_t first;         /* address of the lowest one, 0 when none */
    uint32_t found;          /* the value found there */
};

/* The canary word for address. */
static inline uint32_t FM_MemoryCanary_word(uintptr_t address)
{
    return (uint32_t)address ^ FM_MEMORY_CANARY_KEY;
}

/* Writes the canary words of [start, end). view points at the bytes of
 * start through whatever alias the caller writes RAM with. Returns the
 * number of words written. */
uint32_t FM_MemoryCanary_fill(volatile void *view, uintptr_t start, uintptr_t end);

/* Reads the canary words of [start, end) through view and adds every changed
 * one to damage. Returns the number of words read. */
uint32_t FM_MemoryCanary_check(const volatile void *view, uintptr_t start, uintptr_t end,
                               struct FM_MemoryCanaryDamage *damage);

#endif

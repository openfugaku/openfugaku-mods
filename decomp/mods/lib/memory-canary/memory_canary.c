#include "fm_memory_canary.h"

#define WORD_MASK (FM_MEMORY_CANARY_STRIDE - 1u)

/* The first canary address at or above start; words sit on stride bounds so
 * a span filled whole and later checked in parts agrees word for word. */
static uintptr_t first(uintptr_t start)
{
    return (start + WORD_MASK) & ~(uintptr_t)WORD_MASK;
}

uint32_t FM_MemoryCanary_fill(volatile void *view, uintptr_t start, uintptr_t end)
{
    volatile unsigned char *base = view;
    uintptr_t at;
    uint32_t words = 0;
    for (at = first(start); at < end && end - at >= 4u; at += FM_MEMORY_CANARY_STRIDE) {
        *(volatile uint32_t *)(base + (at - start)) = FM_MemoryCanary_word(at);
        ++words;
    }
    return words;
}

uint32_t FM_MemoryCanary_check(const volatile void *view, uintptr_t start, uintptr_t end,
                               struct FM_MemoryCanaryDamage *damage)
{
    const volatile unsigned char *base = view;
    uintptr_t at;
    uint32_t words = 0;
    for (at = first(start); at < end && end - at >= 4u; at += FM_MEMORY_CANARY_STRIDE) {
        uint32_t value = *(const volatile uint32_t *)(base + (at - start));
        ++words;
        if (value == FM_MemoryCanary_word(at)) continue;
        if (!damage->words || at < damage->first) {
            damage->first = at;
            damage->found = value;
        }
        ++damage->words;
    }
    return words;
}

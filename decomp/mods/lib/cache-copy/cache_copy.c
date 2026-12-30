#include "fm_cache_copy.h"

void FM_cacheCopyLines(void *destination, const void *source, unsigned int bytes)
{
    unsigned int *d = destination;
    const unsigned int *s = source, *end = s + (bytes & ~31u) / 4u;
#ifdef __arm__
    if (s != end)
        __asm__ volatile(
            "1: pld [%[s], #128]\n"
            "   ldm %[s]!, {r4-r7}\n"
            "   stm %[d]!, {r4-r7}\n"
            "   ldm %[s]!, {r4-r7}\n"
            "   stm %[d]!, {r4-r7}\n"
            "   cmp %[s], %[end]\n"
            "   bne 1b\n"
            : [s] "+r"(s), [d] "+r"(d) : [end] "r"(end) : "r4", "r5", "r6", "r7", "cc", "memory");
#endif
    for (end = (const unsigned int *)source + bytes / 4u; s != end;)
        *d++ = *s++;
}

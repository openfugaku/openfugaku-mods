#include "../include/target/fm_caches_provider.h"

/* The EXR II binding: the two Cortex-R4F cores' private, non-coherent L1
 * data caches, 32-byte lines, and the uncached alias in bit 30. There is no
 * whole-cache operation: a set/way walk writes back every dirty line of the
 * calling core, stock's too (README "Whole-cache walks"), so every transfer
 * is by line. The stock line dispatcher is at 0x426b0 and
 * completes without a barrier; every range ends with DSB here. */
void FM_Caches_lineClean(unsigned long address);
void FM_Caches_lineInvalidate(unsigned long address);
void FM_Caches_lineCleanInvalidate(unsigned long address);
void FM_Caches_lineComplete(void);
void FM_Caches_codeInvalidate(void);

#define LINE_BYTES 32u

/* The first and last cache line of [address, address + bytes). */
static unsigned long firstLine(unsigned long address)
{
    return address & ~(unsigned long)(LINE_BYTES - 1u);
}

static unsigned long lastLine(unsigned long address, unsigned int bytes)
{
    return (address + bytes - 1u) & ~(unsigned long)(LINE_BYTES - 1u);
}

static const struct FM_CachesCapabilities capabilities = {
    LINE_BYTES, 0, 0, 1, 1
};

const struct FM_CachesCapabilities *FM_CachesProvider_capabilities(void)
{
    return &capabilities;
}

static unsigned long cached(unsigned long address)
{
    return address & ~(unsigned long)0x40000000u;
}

#ifdef __arm__
/* The same line operations as cache_armv7.c, issued in the loop itself: no
 * call per 32 bytes. */
#define MAINTAIN_LINES(op) \
    do { \
        __asm__ volatile("mcr p15, 0, %0, " op ", 1" :: "r"(first) : "memory"); \
        if (first == last) break; \
        first += LINE_BYTES; \
    } while (1)
#endif

void FM_CachesProvider_range(const void *storage, unsigned int bytes, enum FM_CachesKind kind)
{
    unsigned long first, last;
    if (!storage || !bytes) return;
    first = firstLine(cached((unsigned long)storage));
    last = lastLine(cached((unsigned long)storage), bytes);
#ifdef __arm__
    if (kind == FM_CACHES_CLEAN)
        MAINTAIN_LINES("c7, c10");
    else if (kind == FM_CACHES_INVALIDATE)
        MAINTAIN_LINES("c7, c6");
    else
        MAINTAIN_LINES("c7, c14");
#else
    for (;;) {
        if (kind == FM_CACHES_CLEAN)
            FM_Caches_lineClean(first);
        else if (kind == FM_CACHES_INVALIDATE)
            FM_Caches_lineInvalidate(first);
        else
            FM_Caches_lineCleanInvalidate(first);
        if (first == last) break;
        first += LINE_BYTES;
    }
#endif
    FM_Caches_lineComplete();
}

/* No walk is advertised (walks 0, bulk_bytes 0), so lib/caches never calls this. */
void FM_CachesProvider_all(enum FM_CachesKind kind)
{
    (void)kind;
}

void *FM_CachesProvider_cached(void *storage)
{
    return (void *)cached((unsigned long)storage);
}

void FM_CachesProvider_invalidateCode(void)
{
    FM_Caches_codeInvalidate();
}

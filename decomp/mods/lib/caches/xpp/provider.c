#include "../include/target/fm_caches_provider.h"

/* The X-Processor Pro binding (Cortex-A7 MPCore, X-T20 2.11 / X100F 2.12):
 * by-MVA maintenance to the point of coherency reaches the other core and
 * the L2 through the SCU; what still needs maintenance is a non-coherent bus
 * master (the image engine, the JPEG encoder DMA): clean before a device
 * reads, invalidate before the CPU reads what a device wrote.
 *
 * The target headers set XPP_UNCACHED_ALIAS_MASK and XPP_CPU_CACHE_BULK_BYTES
 * where a body differs (the X-T3 and X-Pro3 have no uncached alias, and the
 * X-Pro3 maintains every range by line). Whole cache: a set/way walk here
 * would have to cover L1 and L2 on both cores; the firmware already has that,
 * so the walks use it. A clean-only walk is not available; a clean+invalidate
 * discards nothing. A freestanding image has no stock walk, so it refuses
 * both walk forms and keeps every range by line. */
#ifndef XPP_UNCACHED_ALIAS_MASK
#define XPP_UNCACHED_ALIAS_MASK 0x40000000u
#endif

#ifndef XPP_CPU_CACHE_FREESTANDING
#ifndef XPP_CPU_CACHE_BULK_BYTES
#define XPP_CPU_CACHE_BULK_BYTES (2u * 1024u * 1024u)
#endif
/* Stock both-core whole data-cache clean+invalidate (returns the runner's status). */
extern int xpp_dcache_clean_invalidate_both(void);
#define CACHES_WALKS 1
#define CACHES_BULK_BYTES ((unsigned int)XPP_CPU_CACHE_BULK_BYTES)
#else
#define CACHES_WALKS 0
#define CACHES_BULK_BYTES 0u
#endif

static unsigned int line_bytes(void)
{
    unsigned int ctr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    return 4u << ((ctr >> 16) & 0xfu);     /* CTR.DminLine: log2 of words */
}

/* The first and last cache line of [address, address + bytes). */
static unsigned long firstLine(unsigned long address, unsigned int line)
{
    return address & ~(unsigned long)(line - 1u);
}

static unsigned long lastLine(unsigned long address, unsigned int bytes, unsigned int line)
{
    return (address + bytes - 1u) & ~(unsigned long)(line - 1u);
}

/* Zero-initialized, so filling it leaves the image's file bytes unchanged:
 * the X-T20 SD boot loader checksums its own image after it runs. */
static struct FM_CachesCapabilities capabilities;

const struct FM_CachesCapabilities *FM_CachesProvider_capabilities(void)
{
    if (!capabilities.line_bytes) {
        capabilities.bulk_bytes = CACHES_BULK_BYTES;
        capabilities.walks = CACHES_WALKS;
        capabilities.claim = 1;
        capabilities.code = 1;
        capabilities.line_bytes = line_bytes();
    }
    return &capabilities;
}

static unsigned long cached(unsigned long address)
{
    return address & ~(unsigned long)XPP_UNCACHED_ALIAS_MASK;
}

void FM_CachesProvider_range(const void *storage, unsigned int bytes, enum FM_CachesKind kind)
{
    unsigned long first, last;
    unsigned int line;
    if (!storage || !bytes) return;
    line = line_bytes();
    first = firstLine(cached((unsigned long)storage), line);
    last = lastLine(cached((unsigned long)storage), bytes, line);
    for (;;) {
        if (kind == FM_CACHES_CLEAN)
            __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(first) : "memory");   /* DCCMVAC */
        else if (kind == FM_CACHES_INVALIDATE)
            __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(first) : "memory");    /* DCIMVAC */
        else
            __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(first) : "memory");   /* DCCIMVAC */
        if (first == last) break;
        first += line;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

void FM_CachesProvider_all(enum FM_CachesKind kind)
{
    (void)kind;   /* there is no clean-only walk here; clean+invalidate discards nothing */
#ifdef XPP_CPU_CACHE_FREESTANDING
    /* No walk is advertised, so the interface never calls this. */
#else
    (void)xpp_dcache_clean_invalidate_both();
#endif
}

void *FM_CachesProvider_cached(void *storage)
{
    return (void *)cached((unsigned long)storage);
}

void FM_CachesProvider_invalidateCode(void)
{
    /* ICIALLUIS reaches both cores in the inner-shareable domain. Finish
     * publishing data before retiring stale code. */
    unsigned int zero = 0;
    __asm__ volatile("dsb ish\n\tmcr p15, 0, %0, c7, c1, 0\n\tdsb ish\n\tisb" :: "r"(zero) : "memory");
}

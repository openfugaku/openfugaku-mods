#include "../include/target/fm_caches_provider.h"

/* The X-Processor 5 binding: AArch64 maintenance by virtual address to the
 * point of coherency (DC CVAC, DC IVAC, DC CIVAC) at the smallest data-cache
 * line size CTR_EL0 reports, whatever the range size: by-address operations
 * reach every cache level and every core in the inner shareable domain,
 * which a set/way walk does not. There is no uncached alias to strip, so a
 * claim returns the storage unchanged.
 *
 * A whole-cache call walks every data or unified level below the level of
 * coherency (CLIDR_EL1.LoC) by set/way, the architecture's sequence
 * (CSSELR_EL1, then CCSIDR_EL1 geometry). It acts on the calling core's
 * caches only, as on ARM32. */

static unsigned int line_bytes(void)
{
    unsigned long ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    return 4u << ((ctr >> 16) & 0xf);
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

static struct FM_CachesCapabilities capabilities = { 0u, 0u, 1, 1, 1 };

const struct FM_CachesCapabilities *FM_CachesProvider_capabilities(void)
{
    if (!capabilities.line_bytes)
        capabilities.line_bytes = line_bytes();
    return &capabilities;
}

void FM_CachesProvider_range(const void *storage, unsigned int bytes, enum FM_CachesKind kind)
{
    unsigned long first, last;
    unsigned int line;
    if (!storage || !bytes) return;
    line = line_bytes();
    first = firstLine((unsigned long)storage, line);
    last = lastLine((unsigned long)storage, bytes, line);
    __asm__ volatile("dsb sy" ::: "memory");
    for (;;) {
        if (kind == FM_CACHES_CLEAN)
            __asm__ volatile("dc cvac, %0" :: "r"(first) : "memory");
        else if (kind == FM_CACHES_INVALIDATE)
            __asm__ volatile("dc ivac, %0" :: "r"(first) : "memory");
        else
            __asm__ volatile("dc civac, %0" :: "r"(first) : "memory");
        if (first == last) break;
        first += line;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static unsigned int leading_zeros(unsigned int value)
{
    return value ? (unsigned int)__builtin_clz(value) : 32u;
}

static void walk_all(int invalidate)
{
    unsigned long clidr, level, coherency;
    __asm__ volatile("mrs %0, clidr_el1" : "=r"(clidr));
    coherency = (clidr >> 24) & 7;
    __asm__ volatile("dmb sy" ::: "memory");
    for (level = 0; level < coherency; level++) {
        unsigned long type = (clidr >> (level * 3)) & 7, ccsidr;
        unsigned int line_shift, ways, sets, way_shift, way, set;
        if (type < 2) continue; /* no cache or instruction cache only */
        __asm__ volatile("msr csselr_el1, %0\n\tisb" :: "r"(level << 1) : "memory");
        __asm__ volatile("mrs %0, ccsidr_el1" : "=r"(ccsidr));
        line_shift = (unsigned int)(ccsidr & 7) + 4;
        ways = (unsigned int)((ccsidr >> 3) & 0x3ff);
        sets = (unsigned int)((ccsidr >> 13) & 0x7fff);
        way_shift = leading_zeros(ways);
        for (way = 0; way <= ways; way++) {
            for (set = 0; set <= sets; set++) {
                unsigned long operand = (level << 1) | ((unsigned long)set << line_shift)
                    | (way_shift < 32 ? (unsigned long)way << way_shift : 0);
                if (invalidate)
                    __asm__ volatile("dc cisw, %0" :: "r"(operand) : "memory");
                else
                    __asm__ volatile("dc csw, %0" :: "r"(operand) : "memory");
            }
        }
    }
    __asm__ volatile("msr csselr_el1, xzr\n\tdsb sy\n\tisb" ::: "memory");
}

void FM_CachesProvider_all(enum FM_CachesKind kind)
{
    walk_all(kind != FM_CACHES_CLEAN);
}

void *FM_CachesProvider_cached(void *storage)
{
    return storage;   /* no uncached alias */
}

void FM_CachesProvider_invalidateCode(void)
{
    __asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb" ::: "memory");
}

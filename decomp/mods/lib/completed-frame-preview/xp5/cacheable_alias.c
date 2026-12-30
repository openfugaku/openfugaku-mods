#include <stdint.h>

#include "x70mod.h"
#include "cacheable_alias.h"

#ifdef COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_CACHEABLE_ALIAS

/* A cacheable alias of the low 1 GiB in level 1 entry
 * movie_preview_cacheable_alias of the stock TTBR0 table. The stock table maps
 * the live buffers with attr1 (Normal non-cacheable) blocks at level 2; on the
 * GFX100RF entry 8 is empty and the table page is EL1 read/write (camera
 * read, 2026-11-26). Nothing writes through the alias. */
#define ALIAS_INDEX COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_CACHEABLE_ALIAS
#define ALIAS_OFFSET ((uint64_t)ALIAS_INDEX << 30)
/* Block, PA 0, AttrIndx 2 (write-back), SH 2, AF, PXN and UXN. */
#define ALIAS_DESCRIPTOR 0x0060000000000609ull

#define ACQUIRE(word) __atomic_load_n(&(word), __ATOMIC_ACQUIRE)
#define RELEASE(word, value) __atomic_store_n(&(word), (value), __ATOMIC_RELEASE)

extern volatile uint64_t mmu_level1_table[512];

#define ALIAS_TABLE ((uintptr_t)mmu_level1_table)
#define ALIAS_ENTRY (&mmu_level1_table[ALIAS_INDEX])

/* 1: the source is read through the alias; 0 not tried; 2 another table,
 * 3 another translation shape, 4 the entry is in use, 6 unmapped again. */
X70_SHARED uint32_t FM_FramePreview_alias;
/* Lines read through the stock mapping while the alias was not usable. */
X70_SHARED uint32_t FM_FramePreview_uncached_rows;

static unsigned cache_line(void)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    return 4u << ((ctr >> 16) & 15);
}

/* This core walks the table the alias was put in. */
static int alias_usable(void)
{
    if (ACQUIRE(FM_FramePreview_alias) != 1)
        return 0;
    uint64_t ttbr;
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(ttbr));
    return (ttbr & 0x0000fffffffff000ull) == ALIAS_TABLE;
}

void FM_FramePreviewXp5_aliasMap(void)
{
    uint64_t ttbr, tcr;
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(ttbr));
    __asm__ volatile("mrs %0, tcr_el1" : "=r"(tcr));
    if ((ttbr & 0x0000fffffffff000ull) != ALIAS_TABLE) {
        FM_FramePreview_alias = 2;
        return;
    }
    /* 4 KiB granule and a 1 GiB level 1 reaching the index. */
    if (((tcr >> 14) & 3) != 0 || (tcr & 63) < 25 || (tcr & 63) > 30) {
        FM_FramePreview_alias = 3;
        return;
    }
    uint64_t entry = *ALIAS_ENTRY;
    if (entry && entry != ALIAS_DESCRIPTOR) {
        FM_FramePreview_alias = 4;
        return;
    }
    if (!entry) {
        *ALIAS_ENTRY = ALIAS_DESCRIPTOR;
        /* An invalid entry is never held in a TLB. */
        __asm__ volatile("dsb ish\n\tisb" ::: "memory");
    }
    RELEASE(FM_FramePreview_alias, 1);
}

void FM_FramePreviewXp5_aliasUnmap(void)
{
    if (ACQUIRE(FM_FramePreview_alias) != 1)
        return;
    RELEASE(FM_FramePreview_alias, 6);
    *ALIAS_ENTRY = 0;
    __asm__ volatile("dsb ishst\n\t"
                     "tlbi vaae1is, %0\n\t"
                     "dsb ish\n\t"
                     "isb" ::"r"(ALIAS_OFFSET >> 12) : "memory");
}

int FM_FramePreviewXp5_aliasRender(FM_FramePreviewRender render, const uint8_t *source,
                                   uint8_t *destination, unsigned width, unsigned rows,
                                   unsigned pitch)
{
    if (!alias_usable()) {
        __atomic_fetch_add(&FM_FramePreview_uncached_rows, rows, __ATOMIC_RELAXED);
        return 0;
    }
    const unsigned line = cache_line();
    const uint8_t *alias = (const uint8_t *)((uintptr_t)source + ALIAS_OFFSET);
    for (unsigned row = 0; row < rows; ++row) {
        uintptr_t start = (uintptr_t)(alias + (uintptr_t)row * pitch);
        uintptr_t end = start + width * 2u;
        /* Never dirty, so invalidating only drops lines a prefetch may have
           filled with an older frame. */
        for (uintptr_t at = start & ~(uintptr_t)(line - 1); at < end; at += line)
            __asm__ volatile("dc ivac, %0" ::"r"(at) : "memory");
        __asm__ volatile("dsb ish" ::: "memory");
        render((const uint8_t *)start, destination + (uintptr_t)row * pitch, width, 1, pitch);
    }
    return 1;
}

#else
/* No alias on this body: cacheable_alias.h answers with no-ops. */
typedef int FM_FramePreviewXp5_noAlias;
#endif

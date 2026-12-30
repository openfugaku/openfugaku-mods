/* include/x70_core1_caches.h */
#include "x70mod.h"
#include "x70_core1_caches.h"
#include "fm_caches.h"
#include "gen/core1_caches_target.generated.h"
#include "spill.h"

extern char __x70mod_rodata_end[], __x70mod_bss_end[];
/* Equal bounds for images without spill. */
extern const unsigned int __x70mod_spill_ranges_start[];
extern const unsigned int __x70mod_spill_ranges_end[];

/* Read and written by both cores: uncached. */
static X70_SHARED struct { const void *storage; unsigned int bytes; } ranges[X70_CORE1_CACHES_RANGES];
static X70_SHARED volatile unsigned int busy;

/* Tasks on either core: IRQs off on this core, then a spinlock. */
static unsigned int enter(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return cpsr;
}
static void leave(unsigned int cpsr)
{
    __sync_lock_release(&busy);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}

int x70_core1_caches_register(const void *storage, unsigned int bytes)
{
    unsigned int i, cpsr;
    if (!storage || !bytes || !FM_Caches_wholeLines(storage, bytes))
        return 0;  /* a range off whole lines is refused (fm_caches.h) */
    cpsr = enter();
    for (i = 0; i < X70_CORE1_CACHES_RANGES && ranges[i].storage; ++i) {}
    if (i < X70_CORE1_CACHES_RANGES) {
        ranges[i].storage = storage;
        ranges[i].bytes = bytes;
    }
    leave(cpsr);
    return i < X70_CORE1_CACHES_RANGES;
}

void x70_core1_caches_unregister(const void *storage)
{
    unsigned int i, cpsr = enter();
    for (i = 0; i < X70_CORE1_CACHES_RANGES; ++i)
        if (storage && ranges[i].storage == storage)
            ranges[i].storage = 0, ranges[i].bytes = 0;
    leave(cpsr);
}

void FM_Core1Caches_drop(void)
{
    unsigned int i, cpsr;
    struct { const void *storage; unsigned int bytes; } held[X70_CORE1_CACHES_RANGES];
    FM_Caches_transfer(__x70mod_rodata_end, (unsigned int)(__x70mod_bss_end - __x70mod_rodata_end), FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Core1Caches_dropSpills(__x70mod_spill_ranges_start, __x70mod_spill_ranges_end,
                              CORE1_CACHES_UNCACHED_ALIAS);
    /* A copy, so the lines are maintained with interrupts on: the job runs while its owners hold them. */
    cpsr = enter();
    for (i = 0; i < X70_CORE1_CACHES_RANGES; ++i) {
        held[i].storage = ranges[i].storage;
        held[i].bytes = ranges[i].bytes;
    }
    leave(cpsr);
    for (i = 0; i < X70_CORE1_CACHES_RANGES; ++i)
        FM_Caches_transfer(held[i].storage, held[i].bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

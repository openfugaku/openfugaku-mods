/* EXR II spare memory, a client of the memory service.
 *
 * The ranges and their one allocation ledger live in lib/memory/exr2.
 * Keeping this interface over that ledger means a block lent through
 * x70_spare_memory_reserve cannot overlap one handed to another service
 * consumer. */
#include "x70mod.h"
#include "../include/x70_spare_memory.h"
#include "fm_caches.h"
#include "fm_critical_sections.h"
#include "fm_memory.h"
#include "x70_core1_caches.h"
#include "fm_memory_runtime.h"

#define UNCACHED_ALIAS 0x40000000u
#define LINE 32u
/* Unplanned cached leases. A planned one is known by its place. The build
 * leaves this many of the core-1 range table's entries to them
 * (UNPLANNED_CACHED in decomp/tools/mod_memory_plan.py). */
#define CACHED_LEASES 4u

/* The cache maintenance a cached lease needs on release belongs to this
 * client, not to the memory service: cache ownership is lib/caches. */
static X70_SHARED struct {
    unsigned int address;
    unsigned int bytes;
} leases[CACHED_LEASES];
static X70_SHARED volatile unsigned int busy;

/* Tasks on either core: IRQs off on this core, then a spinlock. */
static unsigned int enter(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
    FM_Critical_spin(&busy);
    return cpsr;
}

static void leave(unsigned int cpsr)
{
    FM_Critical_spinRelease(&busy);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}

static int remember(unsigned int address, unsigned int bytes)
{
    unsigned int cpsr = enter(), i;
    int found = 0;
    for (i = 0; i < CACHED_LEASES; ++i)
        if (!leases[i].address) {
            leases[i].address = address;
            leases[i].bytes = bytes;
            found = 1;
            break;
        }
    leave(cpsr);
    return found;
}

static int forget(unsigned int address, unsigned int *bytes)
{
    unsigned int cpsr = enter(), i, physical = address & 0x3fffffffu;
    int found = 0;
    for (i = 0; i < CACHED_LEASES; ++i)
        if (leases[i].address == physical) {
            if (bytes) *bytes = leases[i].bytes;
            leases[i].address = leases[i].bytes = 0;
            found = 1;
            break;
        }
    leave(cpsr);
    return found;
}

static int planned(void *storage, unsigned int *bytes)
{
    struct FM_MemoryBlock block = FM_Memory_plannedBlock(storage);
    if (!block.address || block.view != FM_MEMORY_CACHED) return 0;
    *bytes = block.bytes;
    return 1;
}

void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    return FM_Memory_reserveSession(bytes, alignment, FM_MEMORY_DEVICE).address;
}

void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment)
{
    struct FM_MemoryBlock block;
    if (!bytes || bytes > ~31u || alignment < 4 || (alignment & (alignment - 1))) return 0;
    block = FM_Memory_reserveSession((bytes + 31u) & ~31u,
                                     alignment < LINE ? LINE : alignment,
                                     FM_MEMORY_PRIVATE);
    if (!block.address) return 0;
    if (block.view != FM_MEMORY_CACHED ||
        !remember((unsigned int)block.address, block.bytes) ||
        !x70_core1_caches_register(block.address, block.bytes)) {
        (void)forget((unsigned int)block.address, 0);
        FM_Memory_release(block);
        return 0;
    }
    return FM_Caches_claim(block.address, block.bytes, FM_CACHES_NONE);
}

void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view)
{
    struct FM_MemoryBlock block;
    if (view != FM_PLAN_CACHED)
        return FM_Memory_reservePlanned(places, count, bytes, alignment, FM_MEMORY_DEVICE).address;
    block = FM_Memory_reservePlanned(places, count, bytes, alignment, FM_MEMORY_PRIVATE);
    if (!block.address) return 0;
    /* The build counts these entries, so the table has one. */
    if (!x70_core1_caches_register(block.address, block.bytes)) {
        FM_Memory_release(block);
        return 0;
    }
    return FM_Caches_claim(block.address, block.bytes, FM_CACHES_NONE);
}

void x70_spare_memory_release(void *storage)
{
    struct FM_MemoryBlock block = {storage, 0, FM_MEMORY_UNCACHED};
    unsigned int bytes, address = (unsigned int)storage;
    if (!storage) return;
    /* Retire this core's dirty/stale lines before the reservation becomes
     * available to an uncached device buffer or another owner. */
    if (!(address & UNCACHED_ALIAS) && (planned(storage, &bytes) || forget(address, &bytes))) {
        x70_core1_caches_unregister((void *)address);
        FM_Caches_transfer((void *)address, bytes, FM_CACHES_CLEAN_INVALIDATE,
                           FM_CACHES_NONE);
    }
    FM_Memory_release(block);
}

/* Stock's loans: the graphics pool, then the stock heap. A pool block may
 * come as its cached alias and a heap block always does; the borrower gets
 * the uncached alias of whole lines, so no line of this core's cache can be
 * written back over what a device or the other core stores there. */
#define STOCK_LOANS 4u
static X70_SHARED struct {
    struct FM_MemoryRuntime runtime;
    unsigned int storage;           /* the uncached alias lent, 0 while the record is free */
    unsigned int taken;             /* the record is in use while its block is being acquired */
} loans[STOCK_LOANS];

void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment)
{
    unsigned int cpsr, i, cached;
    void *block;
    if (!bytes || bytes > ~(LINE - 1) || alignment < 4 || (alignment & (alignment - 1))) return 0;
    bytes = (bytes + LINE - 1) & ~(LINE - 1);
    if (alignment < LINE) alignment = LINE;
    cpsr = enter();
    for (i = 0; i < STOCK_LOANS && loans[i].taken; ++i) {}
    if (i < STOCK_LOANS) loans[i].taken = 1;
    leave(cpsr);
    if (i == STOCK_LOANS) return 0;
    /* The pool's allocator waits on stock's semaphore: outside the lock. */
    block = FM_MemoryRuntime_acquire(&loans[i].runtime, bytes, alignment);
    if (!block) {
        loans[i].taken = 0;
        return 0;
    }
    cached = (unsigned int)block & ~UNCACHED_ALIAS;
    if (!((unsigned int)block & UNCACHED_ALIAS))
        FM_Caches_transfer(block, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    loans[i].storage = cached | UNCACHED_ALIAS;
    return (void *)loans[i].storage;
}

void x70_spare_memory_return_stock(void *storage)
{
    unsigned int cpsr, i;
    if (!storage) return;
    cpsr = enter();
    for (i = 0; i < STOCK_LOANS && loans[i].storage != (unsigned int)storage; ++i) {}
    if (i < STOCK_LOANS) loans[i].storage = 0;
    leave(cpsr);
    if (i == STOCK_LOANS) return;
    FM_MemoryRuntime_release(&loans[i].runtime, loans[i].runtime.block);
    loans[i].taken = 0;
}

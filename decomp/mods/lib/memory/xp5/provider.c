#include <stdint.h>

#include "x70mod.h"
#include "memory_xp5_target.generated.h"
#include "../include/target/fm_memory_provider.h"
#include "../include/target/fm_xp5_graphics_pool.h"

#define SHARED_BYTES MEMORY_XP5_SHARED_SESSION_BYTES
/* Blocks hold locks, so the arena states its own alignment, as on X-Processor Pro. */
static X70_SHARED unsigned char shared[SHARED_BYTES] __attribute__((aligned(64)));
static X70_SHARED unsigned int used;
/* The device blocks lent: where each starts in the arena and how long it is.
 * A released one leaves the list, since the arena never lends bytes twice;
 * a withheld one stays for the session. A device reservation with no free
 * record is refused, so FM_Memory_holds knows every device block. */
#define DEVICE_BLOCKS 8u
enum { DEVICE_FREE, DEVICE_HELD, DEVICE_WITHHELD };
static X70_SHARED struct {
    unsigned int at;
    unsigned int bytes;
    unsigned int state;
} devices[DEVICE_BLOCKS];
#ifndef FM_MEMORY_HOST_TEST
static X70_SHARED volatile unsigned int busy;
#endif

/* The AArch64 log adapter placed its ring in zeroed shared storage; the
 * provider hands out that same arena for session blocks. A lease comes from
 * stock's graphics pool 0 (none where the body has no pool); its holder
 * releases it when the job ends. */
#ifdef FM_MEMORY_HOST_TEST
unsigned int FM_Memory_providerEnter(void) { return 0; }
void FM_Memory_providerLeave(unsigned int token) { (void)token; }
#else
unsigned int FM_Memory_providerEnter(void)
{
    unsigned long state;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(state) :: "memory");
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return (unsigned int)state;
}

void FM_Memory_providerLeave(unsigned int state)
{
    __sync_lock_release(&busy);
    __asm__ volatile("msr daif, %0" :: "r"((unsigned long)state) : "memory");
}
#endif

struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes,
                                                unsigned int alignment,
                                                enum FM_MemoryShare share,
                                                int lease)
{
    struct FM_MemoryBlock block = {0, 0, FM_MEMORY_UNCACHED};
    unsigned int token, at, record = 0;
    if (!bytes || alignment < 4 || (alignment & (alignment - 1)) ||
        share > FM_MEMORY_DEVICE) return block;
    if (lease) {
        block.address = FM_Xp5GraphicsPool_lease(bytes, alignment);
        if (block.address) block.bytes = bytes;
        return block;
    }
    token = FM_Memory_providerEnter();
    /* Align the block's address, not its offset. */
    at = (unsigned int)((((uintptr_t)shared + used + alignment - 1u) & ~(uintptr_t)(alignment - 1u)) -
                        (uintptr_t)shared);
    if (share == FM_MEMORY_DEVICE)
        while (record < DEVICE_BLOCKS && devices[record].state != DEVICE_FREE) ++record;
    if (at > SHARED_BYTES || bytes > SHARED_BYTES - at || record == DEVICE_BLOCKS) {
        FM_Memory_providerLeave(token);
        return block;
    }
    used = at + bytes;
    if (share == FM_MEMORY_DEVICE) {
        devices[record].at = at;
        devices[record].bytes = bytes;
        devices[record].state = DEVICE_HELD;
    }
    FM_Memory_providerLeave(token);
    block.address = shared + at;
    block.bytes = bytes;
    block.view = share == FM_MEMORY_DEVICE ? FM_MEMORY_UNCACHED : FM_MEMORY_CACHED;
    return block;
}

/* The device record lent exactly as block, or DEVICE_BLOCKS. In the lock. */
static unsigned int deviceRecord(struct FM_MemoryBlock block)
{
    uintptr_t at = (uintptr_t)block.address - (uintptr_t)shared;
    unsigned int record;
    if ((uintptr_t)block.address < (uintptr_t)shared || at >= SHARED_BYTES || block.view != FM_MEMORY_UNCACHED)
        return DEVICE_BLOCKS;
    for (record = 0; record < DEVICE_BLOCKS; ++record)
        if (devices[record].state != DEVICE_FREE && devices[record].at == at && devices[record].bytes == block.bytes)
            break;
    return record;
}

/* The build places nothing on this processor: a planned buffer is a session block. */
struct FM_MemoryBlock FM_Memory_providerReservePlanned(struct fm_memory_place *places, unsigned int count,
                                                       unsigned int bytes, unsigned int alignment,
                                                       enum FM_MemoryShare share)
{
    (void)places;
    (void)count;
    return FM_Memory_providerReserve(bytes, alignment, share, 0);
}

struct FM_MemoryBlock FM_Memory_providerPlannedBlock(const void *storage)
{
    (void)storage;
    return (struct FM_MemoryBlock){0, 0, FM_MEMORY_UNCACHED};
}

void FM_Memory_providerPlanFaults(struct FM_MemoryPlanFaults *out)
{
    /* Field by field: clearing the struct whole compiles to a memset import. */
    out->count = 0;
    out->first = FM_MEMORY_PLAN_OK;
    out->place = 0;
    out->holder = 0;
}

/* Arena bytes are never lent again; a released device block leaves the
 * records unless it is withheld. A lease goes back to the graphics pool. */
void FM_Memory_providerRelease(struct FM_MemoryBlock block)
{
    unsigned int token = FM_Memory_providerEnter(), record = deviceRecord(block);
    if (record < DEVICE_BLOCKS && devices[record].state == DEVICE_HELD) devices[record].state = DEVICE_FREE;
    FM_Memory_providerLeave(token);
    if (record == DEVICE_BLOCKS) (void)FM_Xp5GraphicsPool_release(block.address);
}

int FM_Memory_providerHolds(struct FM_MemoryBlock block)
{
    unsigned int token = FM_Memory_providerEnter(), record = deviceRecord(block);
    int held = record < DEVICE_BLOCKS && devices[record].state == DEVICE_HELD;
    FM_Memory_providerLeave(token);
    return held;
}

int FM_Memory_providerWithhold(struct FM_MemoryBlock block)
{
    unsigned int token = FM_Memory_providerEnter(), record = deviceRecord(block);
    int withheld = record < DEVICE_BLOCKS;
    if (withheld) devices[record].state = DEVICE_WITHHELD;
    FM_Memory_providerLeave(token);
    return withheld;
}

int FM_Memory_providerAvailable(struct FM_MemoryAvailability *out)
{
    unsigned int token;
    if (!out) return 0;
    token = FM_Memory_providerEnter();
    out->free_bytes = SHARED_BYTES - used;
    out->largest_free_bytes = out->free_bytes;
    FM_Memory_providerLeave(token);
    return 1;
}

void *FM_Memory_providerHeapAllocate(unsigned int bytes) { (void)bytes; return 0; }
void FM_Memory_providerHeapFree(void *block) { (void)block; }

static const struct FM_MemoryCapabilities capabilities = {0, 1};

const struct FM_MemoryCapabilities *FM_Memory_providerCapabilities(void)
{
    return &capabilities;
}

/* No fixed free range to guard: owners share a pool stock lends. */
int FM_Memory_providerGuard(void) { return 0; }
int FM_Memory_providerCheck(struct FM_MemoryGuard *out) { (void)out; return 0; }

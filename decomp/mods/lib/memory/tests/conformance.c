#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

#include "target/fm_memory_provider.h"

static unsigned char pool[4096];
static unsigned int used;
static unsigned int reservations, releases;
static int leases;

struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes,
                                                unsigned int alignment,
                                                enum FM_MemoryShare share,
                                                int lease)
{
    struct FM_MemoryBlock block = {0, 0, FM_MEMORY_UNCACHED};
    unsigned int start;
    if (!bytes || alignment < 4 || (alignment & (alignment - 1))) return block;
    start = (used + alignment - 1) & ~(alignment - 1);
    if (start > sizeof pool || bytes > sizeof pool - start) return block;
    block.address = pool + start;
    block.bytes = bytes;
    block.view = share == FM_MEMORY_PRIVATE ? FM_MEMORY_CACHED : FM_MEMORY_UNCACHED;
    used = start + bytes;
    ++reservations;
    if (lease) ++leases;
    return block;
}

struct FM_MemoryBlock FM_Memory_providerReservePlanned(struct fm_memory_place *places, unsigned int count,
                                                       unsigned int bytes, unsigned int alignment,
                                                       enum FM_MemoryShare share)
{
    (void)places; (void)count;
    return FM_Memory_providerReserve(bytes, alignment, share, 0);
}
struct FM_MemoryBlock FM_Memory_providerPlannedBlock(const void *storage)
{
    (void)storage;
    return (struct FM_MemoryBlock){0, 0, FM_MEMORY_UNCACHED};
}
void FM_Memory_providerPlanFaults(struct FM_MemoryPlanFaults *out) { *out = (struct FM_MemoryPlanFaults){0}; }

void FM_Memory_providerRelease(struct FM_MemoryBlock block)
{
    if (block.address) ++releases;
}

/* The fake holds every block it is asked about and counts the questions. */
static unsigned int holds_asked, withholds_asked;
int FM_Memory_providerHolds(struct FM_MemoryBlock block)
{
    (void)block;
    ++holds_asked;
    return 1;
}

int FM_Memory_providerWithhold(struct FM_MemoryBlock block)
{
    (void)block;
    ++withholds_asked;
    return 1;
}

int FM_Memory_providerAvailable(struct FM_MemoryAvailability *out)
{
    out->free_bytes = (unsigned int)sizeof pool - used;
    out->largest_free_bytes = out->free_bytes;
    return 1;
}

void *FM_Memory_providerHeapAllocate(unsigned int bytes) { return malloc(bytes); }
void FM_Memory_providerHeapFree(void *block) { free(block); }

static const struct FM_MemoryCapabilities capabilities = {1, 0};
const struct FM_MemoryCapabilities *FM_Memory_providerCapabilities(void)
{
    return &capabilities;
}

unsigned int FM_Memory_providerEnter(void) { return 0; }
void FM_Memory_providerLeave(unsigned int token) { (void)token; }

static unsigned int freed;
static void release_block(void *block)
{
    ++freed;
    free(block);
}

int main(void)
{
    struct FM_MemoryBlock block;
    struct FM_MemoryAvailability available;
    void *a, *b;
    unsigned char *base;

    assert(!FM_Memory_reserveSession(0, 4, FM_MEMORY_PRIVATE).address);
    assert(!FM_Memory_reserveSession(16, 3, FM_MEMORY_PRIVATE).address);
    block = FM_Memory_reserveSession(100, 16, FM_MEMORY_DEVICE);
    assert(block.address && block.bytes == 100 && block.view == FM_MEMORY_UNCACHED);
    assert(((uintptr_t)block.address & 15u) == 0);
    FM_Memory_release(block);
    assert(releases == 1);

    block = FM_Memory_reserveSession(64, 8, FM_MEMORY_PRIVATE);
    assert(block.address && block.view == FM_MEMORY_CACHED);
    FM_Memory_release(block);
    assert(releases == 2);

    assert(!FM_Memory_reserveLease(0, 4, FM_MEMORY_DEVICE).address);
    assert(!FM_Memory_reserveLease(32, 3, FM_MEMORY_DEVICE).address && !leases);
    block = FM_Memory_reserveLease(32, 4, FM_MEMORY_DEVICE);
    assert(block.address && leases == 1);
    FM_Memory_release(block);
    assert(releases == 3);

    /* A range is asked about only when it lies inside the block. */
    block = FM_Memory_reserveSession(64, 16, FM_MEMORY_DEVICE);
    assert(block.address);
    base = block.address;
    assert(FM_Memory_holds(block, base, 64) && holds_asked == 1);
    assert(FM_Memory_holds(block, base + 63, 1) && FM_Memory_holds(block, base + 16, 48) && holds_asked == 3);
    assert(!FM_Memory_holds(block, base, 65) && !FM_Memory_holds(block, base + 64, 1));
    assert(!FM_Memory_holds(block, base - 1, 2) && !FM_Memory_holds(block, base + 1, 0));
    assert(!FM_Memory_holds(block, base + 32, ~0u));
    assert(!FM_Memory_holds((struct FM_MemoryBlock){0, 64, FM_MEMORY_UNCACHED}, base, 1) && holds_asked == 3);
    assert(FM_Memory_withhold(block) && withholds_asked == 1);
    assert(!FM_Memory_withhold((struct FM_MemoryBlock){0, 64, FM_MEMORY_UNCACHED}));
    assert(!FM_Memory_withhold((struct FM_MemoryBlock){base, 0, FM_MEMORY_UNCACHED}) && withholds_asked == 1);

    assert(FM_Memory_available(&available) && available.free_bytes < sizeof pool);
    assert(!FM_Memory_available(0));

    assert(!FM_Memory_heapAllocate(8));
    FM_Memory_setHeapRelease(release_block);
    a = FM_Memory_heapAllocate(24);
    b = FM_Memory_heapAllocate(8);
    assert(a && b && a != b);
    FM_Memory_heapFree(a);
    assert(freed == 1);
    FM_Memory_heapFree(a);
    assert(freed == 1);
    FM_Memory_teardown();
    assert(freed == 2);
    a = FM_Memory_heapAllocate(8);
    assert(a);
    FM_Memory_setHeapRelease(0);
    FM_Memory_heapFree(a);
    FM_Memory_teardown();
    assert(freed == 2);
    return 0;
}

/* No fixed free range to guard: owners share a pool stock lends. */
int FM_Memory_providerGuard(void) { return 0; }
int FM_Memory_providerCheck(struct FM_MemoryGuard *out) { (void)out; return 0; }

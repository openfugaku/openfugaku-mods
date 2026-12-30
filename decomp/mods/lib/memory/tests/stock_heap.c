/* xpp/stock-heap on the host: the heap is off until the boot subscriber switches it on, then each block comes from
 * the camera's allocator (a fake here) with lib/memory's header, and goes back to it when freed or at teardown. */
#include <assert.h>
#include <stdio.h>
#include "fm_memory.h"

void FM_Memory_stockHeapStart(void);

/* The build maps the stock heap's malloc and free to these (c-tests.json); blocks come from a static arena. */
static unsigned char arena[65536] __attribute__((aligned(16)));
static unsigned int mallocs, frees, last_size, used;
static void *last_block;
void *fake_malloc(unsigned int bytes)
{
    void *block = arena + used;
    ++mallocs;
    last_size = bytes;
    used += (bytes + 15u) & ~15u;
    assert(used <= sizeof arena);
    return last_block = block;
}
void fake_free(void *block) { assert((unsigned char *)block >= arena && (unsigned char *)block < arena + used); ++frees; }
unsigned int FM_Memory_providerEnter(void) { return 0; }
void FM_Memory_providerLeave(unsigned int token) { (void)token; }
struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes, unsigned int alignment, enum FM_MemoryShare share,
                                                int lease)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_UNCACHED};
    (void)bytes; (void)alignment; (void)share; (void)lease;
    return none;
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

void FM_Memory_providerRelease(struct FM_MemoryBlock block) { (void)block; }
int FM_Memory_providerHolds(struct FM_MemoryBlock block) { (void)block; return 0; }
int FM_Memory_providerWithhold(struct FM_MemoryBlock block) { (void)block; return 0; }
int FM_Memory_providerAvailable(struct FM_MemoryAvailability *out) { (void)out; return 0; }
const struct FM_MemoryCapabilities *FM_Memory_providerCapabilities(void) { return 0; }
int FM_Memory_providerGuard(void) { return 0; }
int FM_Memory_providerCheck(struct FM_MemoryGuard *out) { (void)out; return 0; }

int main(void)
{
    unsigned char *a, *b;
    assert(!FM_Memory_heapAllocate(8) && mallocs == 0);       /* off before boot */
    FM_Memory_stockHeapStart();
    a = FM_Memory_heapAllocate(32768);
    assert(a && mallocs == 1 && last_size > 32768 && (void *)a > last_block);
    a[0] = 1; a[32767] = 2;
    b = FM_Memory_heapAllocate(100);
    assert(b && mallocs == 2);
    FM_Memory_heapFree(a);
    assert(frees == 1);
    FM_Memory_heapFree(a);                                     /* not a live block: ignored */
    assert(frees == 1);
    FM_Memory_teardown();                                      /* b goes back */
    assert(frees == 2);
    puts("OK: memory xpp/stock-heap");
    return 0;
}

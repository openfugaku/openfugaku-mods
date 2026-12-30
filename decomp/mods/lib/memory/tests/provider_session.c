#include <assert.h>
#include <stdint.h>

#include "target/fm_memory_provider.h"

/* Session blocks are disjoint, aligned and bounded by the provider's arena. */
static void session_blocks(void)
{
    struct FM_MemoryBlock first, second, refused;
    struct FM_MemoryAvailability available;

    assert(FM_Memory_providerAvailable(&available) && available.free_bytes == 4096u);
    first = FM_Memory_providerReserve(100, 16, FM_MEMORY_PRIVATE, 0);
    second = FM_Memory_providerReserve(100, 16, FM_MEMORY_DEVICE, 0);
    assert(first.address && second.address);
    assert((uintptr_t)first.address + first.bytes <= (uintptr_t)second.address);
    assert(first.view == FM_MEMORY_CACHED && second.view == FM_MEMORY_UNCACHED);
    assert((uintptr_t)first.address % 64 == 0 && (uintptr_t)second.address % 16 == 0);
    refused = FM_Memory_providerReserve(4096, 4, FM_MEMORY_PRIVATE, 0);
    assert(!refused.address);
    assert(!FM_Memory_providerReserve(4, 4, FM_MEMORY_PRIVATE, 1).address);
    assert(FM_Memory_providerAvailable(&available));
    assert(available.free_bytes == 4096u - ((uintptr_t)second.address - (uintptr_t)first.address + second.bytes));

    /* Only a device block is held for a device, and only until it is released. */
    assert(!FM_Memory_providerHolds(first));
    assert(FM_Memory_providerHolds(second));
    assert(!FM_Memory_providerHolds((struct FM_MemoryBlock){second.address, 99, FM_MEMORY_UNCACHED}));
    assert(!FM_Memory_providerHolds((struct FM_MemoryBlock){second.address, 100, FM_MEMORY_CACHED}));
    assert(!FM_Memory_providerWithhold(first));
    FM_Memory_providerRelease(second);
    assert(!FM_Memory_providerHolds(second) && !FM_Memory_providerWithhold(second));

    /* Larger alignments than the arena's own hold for the address, not only for the offset. */
    for (unsigned int alignment = 32; alignment <= 512; alignment *= 2) {
        const struct FM_MemoryBlock block =
            FM_Memory_providerReserve(4, alignment, FM_MEMORY_PRIVATE, 0);
        assert(block.address && (uintptr_t)block.address % alignment == 0);
    }
}

/* A withheld block stays withheld: release does nothing, it is never held
 * again, and no later block overlaps it. */
static void withheld_blocks(void)
{
    struct FM_MemoryBlock device, later;
    device = FM_Memory_providerReserve(256, 64, FM_MEMORY_DEVICE, 0);
    assert(device.address && FM_Memory_providerHolds(device));
    /* The address is aligned, wherever the arena itself starts. */
    assert(((uintptr_t)device.address & 63u) == 0);
    assert(FM_Memory_providerWithhold(device) && !FM_Memory_providerHolds(device));
    assert(FM_Memory_providerWithhold(device));
    FM_Memory_providerRelease(device);
    assert(!FM_Memory_providerHolds(device) && FM_Memory_providerWithhold(device));
    later = FM_Memory_providerReserve(64, 4, FM_MEMORY_DEVICE, 0);
    assert(later.address && (uintptr_t)later.address >= (uintptr_t)device.address + device.bytes);
}

/* Every device block is recorded: with every record taken, a device
 * reservation is refused while other blocks are still lent; a release frees
 * a record, and a withheld block keeps its own. */
static void device_records(void)
{
    struct FM_MemoryBlock blocks[16];
    unsigned int count = 0, i;
    for (;;) {
        blocks[count] = FM_Memory_providerReserve(16, 4, FM_MEMORY_DEVICE, 0);
        if (!blocks[count].address) break;
        assert(++count < sizeof blocks / sizeof blocks[0]);
    }
    assert(count >= 2);
    assert(FM_Memory_providerReserve(16, 4, FM_MEMORY_PRIVATE, 0).address);
    FM_Memory_providerRelease(blocks[0]);
    blocks[0] = FM_Memory_providerReserve(16, 4, FM_MEMORY_DEVICE, 0);
    assert(blocks[0].address && FM_Memory_providerHolds(blocks[0]));
    assert(FM_Memory_providerWithhold(blocks[1]));
    FM_Memory_providerRelease(blocks[1]);
    assert(!FM_Memory_providerReserve(16, 4, FM_MEMORY_DEVICE, 0).address);
    for (i = 0; i < count; ++i)
        if (i != 1) FM_Memory_providerRelease(blocks[i]);
}

int main(void)
{
    session_blocks();
    withheld_blocks();
    device_records();
    return 0;
}

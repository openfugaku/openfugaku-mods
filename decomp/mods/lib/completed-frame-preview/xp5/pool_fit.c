#include <stdint.h>

#include "pool_fit.h"

#define READ32(address) (*(volatile const uint32_t *)(uintptr_t)(address))
#define READ64(address) (*(volatile const uint64_t *)(uintptr_t)(address))

/* The allocator's records lie below its root: allocation records (0x28 bytes)
 * in [root - 0x36000, root - 0xe000), extent nodes (0x38 bytes) in
 * [root - 0xe000, root). The same allocator on the X-E5 1.12 and the
 * GFX100RF 1.14 (fc_graphics_allocate, instruction for instruction). */
#define RECORDS_BELOW 0x36000u
#define NODES_BELOW 0xe000u
#define RECORD_BYTES 0x28u
#define NODE_BYTES 0x38u
/* Splitting a free extent takes node records from the free list at root
 * +0x20; the list's first ones must be the allocator's own before it runs. */
#define FREE_NODES_CHECKED 3u

static int in_records(uint64_t pointer, uint64_t start, uint64_t end, uint32_t stride)
{
    return pointer >= start && pointer < end && (pointer - start) % stride == 0;
}

uintptr_t FM_FramePreviewXp5_fittingBlock(uintptr_t root, uintptr_t extents, uint32_t pool_size,
                                          uint32_t bytes)
{
    const uint64_t records = root - RECORDS_BELOW, nodes = root - NODES_BELOW;
    const uint64_t pool_start = READ64(root + 0x30);
    const uint64_t pool_end = pool_start + pool_size;
    if (!pool_start || READ64(root + 0x38) != pool_start || READ32(root + 0x44) != pool_size ||
        READ32(extents + 0x30) != 1 || !in_records(READ64(root + 8), records, nodes, RECORD_BYTES))
        return 0;
    uint64_t free_node = READ64(root + 0x20);
    for (unsigned i = 0; i < FREE_NODES_CHECKED; ++i) {
        if (!in_records(free_node, nodes, root, NODE_BYTES))
            return 0;
        free_node = READ64(free_node + 8);
    }
    uint64_t node = READ64(extents + 8);
    for (unsigned i = 0; node != extents && i < 256; ++i) {
        if (!in_records(node, nodes, root, NODE_BYTES))
            return 0;
        uint64_t start = READ64(node + 0x28);
        uint32_t size = READ32(node + 0x30);
        if (start < pool_start || start > pool_end || size > pool_end - start)
            return 0;
        uint64_t aligned = (start + 127) & ~UINT64_C(127);
        if (READ32(node + 0x34) == 1 && aligned + bytes <= start + size)
            return (uintptr_t)aligned;
        node = READ64(node + 8);
    }
    return 0;
}

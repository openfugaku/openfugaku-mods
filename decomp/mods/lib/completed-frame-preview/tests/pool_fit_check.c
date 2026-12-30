#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pool_fit.h"

/* A graphics pool 0 description as the allocator keeps it, in host memory:
 * allocation records and extent nodes below the root, the extent root right
 * after it (graphics_pool_root + 0x58 on both bodies). */
enum { BELOW = 0x36000, NODES = 0xe000, POOL = 10 << 20, LEASE = 0x200000 };
static const uint64_t pool_start = 0x0a4b8000u;
static uint8_t *memory;
static uintptr_t root, extents;

static void put64(uintptr_t address, uint64_t value) { memcpy((void *)address, &value, 8); }
static void put32(uintptr_t address, uint32_t value) { memcpy((void *)address, &value, 4); }
static uintptr_t node(unsigned index) { return root - NODES + index * 0x38u; }

static void extent(unsigned index, uint64_t start, uint32_t size, uint32_t free, uintptr_t next)
{
    put64(node(index) + 8, next);
    put64(node(index) + 0x28, start);
    put32(node(index) + 0x30, size);
    put32(node(index) + 0x34, free);
}

/* The camera's shape: a used extent, then a free one with room for the lease;
 * free node records 10, 11, 12 linked from root + 0x20. */
static void healthy(void)
{
    memset(memory, 0, BELOW + 0x100);
    put64(root + 8, root - BELOW + 7 * 0x28u);
    put64(root + 0x20, node(10));
    put64(node(10) + 8, node(11));
    put64(node(11) + 8, node(12));
    put64(node(12) + 8, 0);
    put64(root + 0x30, pool_start);
    put64(root + 0x38, pool_start);
    put32(root + 0x44, POOL);
    put64(extents + 8, node(0));
    put32(extents + 0x30, 1);
    extent(0, pool_start, 0x101500, 0, node(1));
    extent(1, pool_start + 0x101500, POOL - 0x101500, 1, extents);
}

static uintptr_t fit(void) { return FM_FramePreviewXp5_fittingBlock(root, extents, POOL, LEASE); }

int main(void)
{
    memory = aligned_alloc(0x1000, BELOW + 0x1000);
    assert(memory);
    root = (uintptr_t)memory + BELOW;
    extents = root + 0x58;

    healthy();
    assert(fit() == ((pool_start + 0x101500 + 127) & ~(uint64_t)127));

    /* A free node record list the allocator does not own is refused before it
     * would allocate from it: the first, second or third record outside the
     * node records, or off their stride. */
    healthy(); put64(root + 0x20, 0);
    assert(fit() == 0);
    healthy(); put64(node(10) + 8, root + 0x10);
    assert(fit() == 0);
    healthy(); put64(node(11) + 8, node(12) + 4);
    assert(fit() == 0);
    healthy(); put64(node(11) + 8, root - BELOW);
    assert(fit() == 0);
    /* Only the first three are read. */
    healthy(); put64(node(12) + 8, 0xdead);
    assert(fit() != 0);

    /* The pool description itself. */
    healthy(); put32(root + 0x44, POOL / 2);
    assert(fit() == 0);
    healthy(); put64(root + 0x38, pool_start + 0x1000);
    assert(fit() == 0);
    healthy(); put64(root + 8, root - NODES);
    assert(fit() == 0);
    healthy(); put32(extents + 0x30, 2);
    assert(fit() == 0);

    /* Extents: a used or too small extent is passed over, a node outside the
     * node records or an extent outside the pool refuses. */
    healthy(); put32(node(1) + 0x34, 0);
    assert(fit() == 0);
    healthy(); put32(node(1) + 0x30, LEASE - 1);
    assert(fit() == 0);
    healthy(); put64(node(0) + 8, root + 0x40);
    assert(fit() == 0);
    healthy(); put64(node(1) + 0x28, pool_start + POOL + 0x80);
    assert(fit() == 0);

    free(memory);
    return 0;
}

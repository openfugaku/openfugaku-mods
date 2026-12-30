/* Leases from stock's graphics pool 0. The pool serves the camera's own
 * pictures, so a holder keeps a lease for one job and releases it.
 *
 * Before asking, the free list is walked under the pool's lock for the block
 * stock's allocator will take. A lease that does not fit, that would leave
 * stock too little, or whose block is not mapped uncached is refused: stock's
 * allocator is never asked to fail. A block other than the one found goes
 * straight back. */
#include <stddef.h>
#include <stdint.h>
#include "../../include/target/fm_xp5_graphics_pool.h"
#include "memory_xp5_graphics_pool_target.generated.h"

/* The mutex stock takes around its own pool 0 allocations, and the pool's size. */
#define POOL_LOCK MEMORY_XP5_GRAPHICS_POOL_GRAPHICS_POOL_LOCK
#define POOL_BYTES MEMORY_XP5_GRAPHICS_POOL_GRAPHICS_POOL_BYTES
#define HEADROOM 0x200000u     /* one free extent of this size stays for stock */
#define EXTENT_STEPS 64

/* Stock's pool records: the root names the heap twice, its size, its first
 * bookkeeping row and its extent chain; the extent list head and each extent
 * row link the next row at +8. */
enum {
    ROOT_BOOKKEEPING = 0x08, ROOT_CHAIN = 0x20, ROOT_HEAP = 0x30, ROOT_HEAP_AGAIN = 0x38, ROOT_BYTES = 0x44,
    CHAIN_ROWS = 3,
    LIST_NEXT = 0x08, LIST_ACTIVE = 0x30,
    EXTENT_NEXT = 0x08, EXTENT_START = 0x28, EXTENT_SIZE = 0x30, EXTENT_FREE = 0x34,
};

extern uint8_t graphics_pool0_heap[];
extern const volatile uint8_t graphics_pool0_root[0x48], graphics_pool0_extents[0x38];
extern const volatile uint8_t graphics_pool_bookkeeping_records[0x1000][0x28];
extern const volatile uint8_t graphics_pool_extent_records[0x400][0x38];
extern int fc_graphics_lock(unsigned lock, int wait);
extern int fc_graphics_unlock(unsigned lock);
extern uintptr_t fc_graphics_allocate(unsigned bytes, unsigned alignment, unsigned pool);
extern void fc_graphics_release(uintptr_t address);

#define POOL_START ((uintptr_t)graphics_pool0_heap)
#define POOL_END (POOL_START + POOL_BYTES)
#define READ32(address) (*(volatile const uint32_t *)(uintptr_t)(address))
#define READ64(address) (*(volatile const uint64_t *)(uintptr_t)(address))
#define IN_ROWS(pointer, rows) in_rows(pointer, (uintptr_t)(rows), sizeof(rows), sizeof((rows)[0]))

static int in_rows(uint64_t pointer, uintptr_t rows, uintptr_t bytes, uintptr_t stride)
{
    return pointer >= rows && pointer < rows + bytes && (pointer - rows) % stride == 0;
}

/* Whether the root describes this pool and its list is in use. */
static int pool_as_known(void)
{
    const uintptr_t root = (uintptr_t)graphics_pool0_root;
    uint64_t row;
    if (READ64(root + ROOT_HEAP) != POOL_START || READ64(root + ROOT_HEAP_AGAIN) != POOL_START ||
        READ32(root + ROOT_BYTES) != POOL_BYTES || READ32((uintptr_t)graphics_pool0_extents + LIST_ACTIVE) != 1 ||
        !IN_ROWS(READ64(root + ROOT_BOOKKEEPING), graphics_pool_bookkeeping_records))
        return 0;
    row = READ64(root + ROOT_CHAIN);
    for (int i = 0; i < CHAIN_ROWS; i++) {
        if (!IN_ROWS(row, graphics_pool_extent_records)) return 0;
        row = READ64(row + EXTENT_NEXT);
    }
    return 1;
}

/* The block stock's allocator takes for this request, the first fit in its
 * list, or 0: it does not fit, no free extent of HEADROOM would be left, or a
 * record is not what the pool is known to look like. */
static uintptr_t fitting_block(uint32_t bytes, uint32_t alignment)
{
    const uintptr_t list = (uintptr_t)graphics_pool0_extents;
    uintptr_t found = 0;
    int room_left = 0;
    uint64_t row;
    int i;
    if (!pool_as_known()) return 0;
    row = READ64(list + LIST_NEXT);
    for (i = 0; row != list && i < EXTENT_STEPS; i++) {
        if (!IN_ROWS(row, graphics_pool_extent_records)) return 0;
        const uint64_t start = READ64(row + EXTENT_START);
        uint64_t left = READ32(row + EXTENT_SIZE);
        if (start < POOL_START || start > POOL_END || left > POOL_END - start) return 0;
        if (READ32(row + EXTENT_FREE) == 1) {
            const uint64_t aligned = (start + alignment - 1) & ~(uint64_t)(alignment - 1);
            if (!found && aligned + bytes <= start + left) {
                found = aligned;
                left = start + left - (aligned + bytes);
            }
            if (left >= HEADROOM) room_left = 1;
        }
        row = READ64(row + EXTENT_NEXT);
    }
    return row == list && room_left ? found : 0;
}

void *FM_Xp5GraphicsPool_lease(unsigned int bytes, unsigned int alignment)
{
    uintptr_t expected, address = 0;
    int unlocked;
    if (alignment < FM_XP5_GRAPHICS_POOL_ALIGNMENT) alignment = FM_XP5_GRAPHICS_POOL_ALIGNMENT;
    if (!bytes || bytes > POOL_BYTES || alignment & (alignment - 1) || fc_graphics_lock(POOL_LOCK, 0)) return NULL;
    expected = fitting_block(bytes, alignment);
    /* The allocator takes its alignment negated. */
    if (expected && FM_Xp5GraphicsPool_isUncached((const void *)expected, bytes))
        address = fc_graphics_allocate(bytes, 0u - alignment, 0);
    unlocked = !fc_graphics_unlock(POOL_LOCK);
    if (address && (address != expected || !unlocked)) {
        fc_graphics_release(address);
        address = 0;
    }
    return (void *)address;
}

int FM_Xp5GraphicsPool_release(void *address)
{
    const uintptr_t at = (uintptr_t)address;
    if (at < POOL_START || at >= POOL_END) return 0;
    fc_graphics_release(at);
    return 1;
}

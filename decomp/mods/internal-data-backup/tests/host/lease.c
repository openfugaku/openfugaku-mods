/* Fake spare memory with fake cache and core-1 hooks under lib/memory/xp4/spare_memory.c. The allocator deals in
 * physical addresses below 1 GiB, so the test links this array at a fixed one. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../../xpp/backup.h"
#include "fm_caches.h"
#include "x70_core1_caches.h"
#include "x70_spare_memory.h"
#include "block.h"

enum { SPARE = 0x10000000, SECOND_RANGE = 0x11000, SPARE_BYTES = 0x50000 };
static unsigned char spare[SPARE_BYTES] __attribute__((section(".spare"), aligned(4096)));
static void *other;             /* another user's lease */
static int ours;                /* this file reserves or releases, not the job */

char *block_address(void)
{
    assert((uintptr_t)spare == SPARE);
    return (char *)spare + SECOND_RANGE;    /* the first range is too small */
}

int x70_core1_caches_register(const void *storage, unsigned int bytes)
{
    assert(bytes == FM_BACKUP_BLOCK_BYTES && storage == block_address());
    if (!ours) block_taken();
    return 1;
}

void x70_core1_caches_unregister(const void *storage)
{
    assert(storage == block_address());
    if (!ours) block_released();
}

void *(FM_Caches_claim)(void *storage, unsigned int bytes, enum FM_CachesFlags flags)
{
    assert(bytes == FM_BACKUP_BLOCK_BYTES && flags == FM_CACHES_NONE);
    return storage;
}

int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    if (kind == FM_CACHES_CLEAN) {
        assert(flags == FM_CACHES_NONE);
        block_cleaned(storage, bytes);
        return 1;
    }
    assert(storage == block_address() && bytes == FM_BACKUP_BLOCK_BYTES);
    assert(kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE);
    memset(block_address(), 0xdd, bytes);   /* a released block belongs to its next user */
    return 1;
}

void block_refuse(int refuse)
{
    ours = 1;
    if (refuse) {
        other = x70_spare_memory_reserve_cached(FM_BACKUP_BLOCK_BYTES, FM_BACKUP_ALIGNMENT);
        assert(other);
    } else {
        x70_spare_memory_release(other);
        other = 0;
    }
    ours = 0;
}

int block_held(void)
{
    void *probe;
    ours = 1;
    /* Two blocks do not fit, so the allocator has room only when the job's lease is gone. */
    probe = x70_spare_memory_reserve_cached(FM_BACKUP_BLOCK_BYTES, FM_BACKUP_ALIGNMENT);
    x70_spare_memory_release(probe);
    ours = 0;
    return !probe;
}

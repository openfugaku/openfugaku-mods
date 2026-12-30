#include "fm_rec_buffers.h"
#include "fm_camera_state.h"
#include "fm_fixed_memory.h"
#include "fm_cardio.h"
#include <stdint.h>

enum { MAIN_JPEG = 34, MAX_BYTES = 2 * 1024 * 1024 + 64 };

static unsigned padding(const struct x70_record_memory *slot)
{
    return -slot->address & 63u;
}

void *FM_RecBuffers_data(struct FM_RecBuffers *pool, unsigned index)
{
    if (!pool || pool->count > 2 || index >= pool->count) return 0;
    const struct x70_record_memory *slot = &pool->slots[index];
    /* Stock compares physical addresses, masking both alias bits. */
    if (pool->generation != FM_fixedLoan.generation || slot->address >> 30 != 1 || !FM_CameraState_recIdle() ||
        x70_record_memory_check_many(pool->slots, pool->count)) {
        pool->count = 0;
        return 0;
    }
    return (void *)(uintptr_t)(slot->address + padding(slot));
}

int FM_RecBuffers_release(struct FM_RecBuffers *pool)
{
    if (!pool) return 0;
    if (!pool->active) return 1;
    pool->count = 0;
    for (int i = 1; i >= 0; --i) {
        struct x70_record_memory *slot = &pool->slots[i];
        if (!slot->code) continue;
        /* A timed-out read can still own the destination. Stock release
         * also rechecks the resource set and ledger before touching either. */
        if (FM_Cardio_transferPending()) return 0;
        if (pool->generation == FM_fixedLoan.generation &&
            x70_record_memory_release(slot)) return 0;
        slot->code = 0;
    }
    pool->active = 0;
    __sync_lock_release(&FM_fixedLoan.active);
    return 1;
}

int FM_RecBuffers_acquire(struct FM_RecBuffers *pool, unsigned count, unsigned bytes)
{
    const struct x70_record_memory_limits limits = {FM_fixedLoan.start, FM_fixedLoan.end, 0, 0};
    if (!pool || !count || count > 2 || !bytes || bytes > MAX_BYTES ||
        limits.minimum >= limits.maximum || pool->active ||
        !__sync_bool_compare_and_swap(&FM_fixedLoan.active, 0, 1)) return 0;
    pool->active = 1;
    pool->generation = FM_fixedLoan.generation;

    for (unsigned i = 0; i < count; ++i) {
        struct x70_record_memory *slot = &pool->slots[i];
        if (!FM_CameraState_recIdle() || x70_record_memory_reserve(MAIN_JPEG, &limits, slot))
            goto fail;
        /* X70 still and advanced filter sets alone have 88 JPEG slices.
         * Preserve the allocator's uncached alias and align inside the lease. */
        if (slot->selected > 1 || slot->address >> 30 != 1 ||
            slot->bytes < bytes + padding(slot)) goto fail;
    }
    pool->count = count;
    if (FM_RecBuffers_data(pool, 0)) return 1;
fail:
    FM_RecBuffers_release(pool);
    return 0;
}

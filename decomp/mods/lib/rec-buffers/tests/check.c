#include "fm_rec_buffers.h"
#include "fm_fixed_memory.h"
struct FM_LoanWindow FM_fixedLoan = {0x08000000, 0x20000000, 0, 0};
#include "fm_camera_state.h"
#include "fm_cardio.h"
#include <assert.h>
#include <stdint.h>

enum { MAXIMUM = 2 * 1024 * 1024 + 64 };
static unsigned bank, owned, attempts, released, capacity = MAXIMUM + 32;
static unsigned base = 0x52b9d560u;
static int idle = 1, dma, shortage, stale, failRelease, transition;

FM_CameraStateSample FM_CameraState_sample(unsigned required)
{
    assert(required == FM_CAMERA_STATE_REC_IDLE);
    return (FM_CameraStateSample){.valid = required, .values.recIdle = idle};
}

int FM_Cardio_transferPending(void) { return dma; }

int x70_record_memory_reserve(unsigned group, const struct x70_record_memory_limits *limits,
                              struct x70_record_memory *out)
{
    assert(group == 34 && idle && !out->code && owned < 2);
    assert(limits->minimum == 0x08000000 && limits->maximum == 0x20000000);
    ++attempts;
    if (shortage && owned) return 1;
    *out = (struct x70_record_memory){
        .code = owned + 1, .group = group, .selected = bank, .bytes = capacity,
        .address = base + owned * 2466592u
    };
    ++owned;
    if (transition) idle = 0;
    return 0;
}

int x70_record_memory_check_many(const struct x70_record_memory *slots, unsigned count)
{
    assert(count && count == owned);
    for (unsigned i = 0; i < count; ++i) {
        assert(slots[i].code == (int)i + 1 && slots[i].group == 34);
        if (slots[i].selected != bank || stale == slots[i].code) return -5;
    }
    return 0;
}

int x70_record_memory_release(struct x70_record_memory *slot)
{
    assert(!dma && slot->code == (int)owned && owned);
    if (slot->selected != bank || stale == slot->code || failRelease == slot->code) return -5;
    ++released;
    --owned;
    return 0; /* The stock descriptor can retain its code. */
}

int main(void)
{
    struct FM_RecBuffers pool = {0};
    assert(FM_RecBuffers_release(&pool));
    assert(!FM_RecBuffers_data(&pool, 0));
    assert(!FM_RecBuffers_acquire(&pool, 0, 1));
    assert(!FM_RecBuffers_acquire(&pool, 3, 1));
    assert(!FM_RecBuffers_acquire(&pool, 1, 0));
    assert(!FM_RecBuffers_acquire(&pool, 1, MAXIMUM + 1));
    idle = 0;
    assert(!FM_RecBuffers_acquire(&pool, 1, MAXIMUM) && !attempts);
    idle = 1;
    assert(FM_RecBuffers_acquire(&pool, 2, MAXIMUM));
    assert((uintptr_t)FM_RecBuffers_data(&pool, 0) == base + 32);
    assert((uintptr_t)FM_RecBuffers_data(&pool, 1) == base + 2466592u);
    assert(!FM_RecBuffers_data(&pool, 2));
    assert(!FM_RecBuffers_acquire(&pool, 1, 1) && attempts == 2);

    dma = 1;
    assert(!FM_RecBuffers_release(&pool) && !released && !FM_RecBuffers_data(&pool, 0));
    dma = 0;
    failRelease = 1;
    assert(!FM_RecBuffers_release(&pool) && released == 1 && owned == 1);
    assert(!FM_RecBuffers_acquire(&pool, 1, 1));
    failRelease = 0;
    assert(FM_RecBuffers_release(&pool) && FM_RecBuffers_release(&pool) && released == 2);

    shortage = failRelease = 1;
    assert(!FM_RecBuffers_acquire(&pool, 2, 1) && owned == 1);
    assert(!FM_RecBuffers_data(&pool, 0) && !FM_RecBuffers_release(&pool));
    shortage = failRelease = 0;
    assert(FM_RecBuffers_release(&pool) && !owned);

    --capacity;
    assert(!FM_RecBuffers_acquire(&pool, 1, MAXIMUM) && !owned);
    ++capacity;
    base &= ~0x40000000u;
    assert(!FM_RecBuffers_acquire(&pool, 1, 1) && !owned);
    base |= 0x40000000u;
    bank = 2;
    assert(!FM_RecBuffers_acquire(&pool, 1, 1) && !owned);
    bank = 1;
    transition = 1;
    assert(!FM_RecBuffers_acquire(&pool, 2, 1) && !owned);
    transition = 0;
    idle = 1;
    assert(FM_RecBuffers_acquire(&pool, 1, 1));
    assert(FM_RecBuffers_data(&pool, 0) && !FM_RecBuffers_data(&pool, 1));
    bank = 0;
    assert(!FM_RecBuffers_data(&pool, 0) && !FM_RecBuffers_release(&pool));
    bank = 1;
    assert(!FM_RecBuffers_data(&pool, 0) && FM_RecBuffers_release(&pool));

    assert(FM_RecBuffers_acquire(&pool, 1, 1));
    pool.slots[0].address &= ~0x40000000u;
    assert(!FM_RecBuffers_data(&pool, 0) && FM_RecBuffers_release(&pool));
    assert(FM_RecBuffers_acquire(&pool, 1, 1));
    idle = 0;
    assert(!FM_RecBuffers_data(&pool, 0) && FM_RecBuffers_release(&pool));
    idle = 1;

    stale = 2;
    assert(!FM_RecBuffers_acquire(&pool, 2, 1) && !FM_RecBuffers_data(&pool, 0));
    stale = 0;
    assert(FM_RecBuffers_release(&pool));
    assert(FM_RecBuffers_acquire(&pool, 2, 1));
    stale = 2;
    assert(!FM_RecBuffers_data(&pool, 0) && !FM_RecBuffers_release(&pool));
    stale = 0;
    assert(FM_RecBuffers_release(&pool) && !owned);
    assert(FM_RecBuffers_acquire(&pool, 2, 1));
    struct FM_RecBuffers other = {0};
    assert(!FM_RecBuffers_acquire(&other, 1, 1));
    ++FM_fixedLoan.generation;
    owned = 0;
    dma = 1;
    assert(!FM_RecBuffers_data(&pool, 0) && !FM_RecBuffers_release(&pool));
    assert(FM_fixedLoan.active);
    dma = 0;
    assert(FM_RecBuffers_release(&pool) && !FM_fixedLoan.active);
    return 0;
}

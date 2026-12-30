/* Stock's cached words to FM_PowerBatteries. No stock name: host tested. */
#ifndef FM_POWER_XP5_BATTERIES_H
#define FM_POWER_XP5_BATTERIES_H

#include "../include/fm_power.h"

/* Stock's slot order: body, grip 1 (right), grip 2 (left). */
struct FM_PowerXp5_Cache {
    uint32_t attached[3];
    uint16_t percent[3], full[3], remaining[3];
    uint8_t health[3];
    uint8_t usbPower;
    uint32_t ticks;
};

static inline struct FM_PowerBattery FM_PowerXp5_battery(const struct FM_PowerXp5_Cache *cache, int stock)
{
    return (struct FM_PowerBattery){
        .percent = cache->percent[stock] > 100 ? 100 : cache->percent[stock],
        .fullMah = cache->full[stock],
        .remainingMah = cache->remaining[stock],
        .healthPercent = cache->health[stock],
        .present = cache->attached[stock] == 1,
    };
}

static inline void FM_PowerXp5_decode(const struct FM_PowerXp5_Cache *cache, struct FM_PowerBatteries *out)
{
    out->slot[FM_POWER_SLOT_BODY] = FM_PowerXp5_battery(cache, 0);
    out->slot[FM_POWER_SLOT_GRIP_RIGHT] = FM_PowerXp5_battery(cache, 1);
    out->slot[FM_POWER_SLOT_GRIP_LEFT] = FM_PowerXp5_battery(cache, 2);
    out->ticks10ms = cache->ticks;
    out->usbPower = cache->usbPower == 1;
}

/* One writer, any number of readers: `sequence` is odd while the writer is in,
 * and 0 before the first value. */
struct FM_PowerXp5_Shared {
    uint32_t sequence;
    struct FM_PowerBatteries value;
};

static inline void FM_PowerXp5_write(struct FM_PowerXp5_Shared *shared, const struct FM_PowerBatteries *value)
{
    const uint32_t sequence = shared->sequence;
    __atomic_store_n(&shared->sequence, sequence + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    shared->value = *value;
    __atomic_store_n(&shared->sequence, sequence + 2u ? sequence + 2u : 2u, __ATOMIC_RELEASE);
}

static inline int FM_PowerXp5_read(const struct FM_PowerXp5_Shared *shared, struct FM_PowerBatteries *out)
{
    /* The writer copies a few words twice a second; a reader above its priority
     * must not spin for it, so this gives up. */
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t before = __atomic_load_n(&shared->sequence, __ATOMIC_ACQUIRE);
        if (!before || before & 1u)
            continue;
        *out = shared->value;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (__atomic_load_n(&shared->sequence, __ATOMIC_RELAXED) == before)
            return 0;
    }
    return -11;
}

#endif

#include "fm_interval_exposure.h"

__attribute__((noinline)) int FM_IntervalExposure_apply(const struct FM_IntervalExposure *run, int value, int weight)
{
    int sum = 0, i;
    if (!run->frames) return value;
    for (i = 0; i < run->frames; ++i) sum += run->history[i];
    sum /= run->frames;
    return sum + weight * (value - sum) / 100;
}

static void push(struct FM_IntervalExposure *run, int value)
{
    int i;
    for (i = FM_INTERVAL_EXPOSURE_FRAMES - 1; i; --i) run->history[i] = run->history[i - 1];
    run->history[0] = (int16_t)value;
    if (run->frames < FM_INTERVAL_EXPOSURE_FRAMES) ++run->frames;
}

int FM_IntervalExposure_smooth(struct FM_IntervalExposure *run, int value, uint32_t taken, int weight)
{
    if (!run->running) {
        run->running = true;
        run->frames = 0;
    } else if (taken != run->taken) {
        push(run, run->metered);
    }
    run->taken = taken;
    run->metered = value;
    return FM_IntervalExposure_apply(run, value, weight);
}

void FM_IntervalExposure_end(struct FM_IntervalExposure *run) { run->running = false; }

int FM_IntervalExposure_slowestTv(uint32_t seconds)
{
    uint32_t whole = 0, fraction = 0, bit;
    uint64_t x;
    while (seconds >> (whole + 1)) ++whole;
    /* Mantissa in [1, 2) as Q30; each squaring yields one fractional bit. */
    x = ((uint64_t)seconds << 30) >> whole;
    for (bit = 1u << 23; bit; bit >>= 1) {
        x = (x * x) >> 30;
        if (x >= 2ull << 30) { fraction |= bit; x >>= 1; }
    }
    /* floor(100 x log2): a longer exposure never fits, so round Tv up. */
    return -(int)((100ull * ((uint64_t)whole << 24 | fraction)) >> 24);
}

bool FM_IntervalExposure_still(int32_t *counted, bool active, int count, int times)
{
    bool final;
    if (active) {
        *counted = count;
        return true;
    }
    final = *counted && *counted == times - 1;
    *counted = 0;
    return final;
}

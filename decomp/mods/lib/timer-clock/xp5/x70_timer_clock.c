#include "../include/x70_timer_clock.h"
#include "x70mod.h"

/* X-Processor 5 bodies read the architected virtual counter (CNTVCT_EL0) and
 * its frequency (CNTFRQ_EL0): no MMIO, no kernel tick word and no reload
 * period, so the EXR II calibration does not apply. The timestamp is the
 * counter converted to the nominal X70_TIMER_CLOCK_HZ. raw.tick and raw.count
 * hold the counter's high and low words, raw.reload the frequency and
 * raw.control 0; direction is always +1. */

/* Physical XP5 bootloaders leave CNTFRQ_EL0 at 0 while CNTVCT_EL0 runs near
 * 9.8 MHz (X-T5 9.866, X-M5 9.811 MHz; X-E5 1.12 also reads 0): the nominal
 * rate lib/still-passes/xp5 falls back to as well. Emulators set CNTFRQ_EL0. */
enum { XP5_DEFAULT_COUNTER_HZ = 9800000u };

X70_SHARED struct timer_clock_state x70_timer_clock_state;

static unsigned long long counter(void)
{
    unsigned long long value;
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(value) : : "memory");
    return value;
}

static unsigned long long frequency(void)
{
    unsigned long long value;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
    return value;
}

int x70_timer_clock_read(struct timer_clock_sample *out)
{
    unsigned long long hz = timer_clock_counter_hz(frequency(), XP5_DEFAULT_COUNTER_HZ), count;
    unsigned int attempt, timestamp, previous;
    out->timestamp = 0;
    out->direction = 0;
    out->raw = (struct timer_clock_raw){0};
    out->raw.reload = (unsigned int)hz;
    if (hz >> 32) return -1;
    for (attempt = 0; attempt < 8; ++attempt) {
        count = counter();
        out->raw.tick = (unsigned int)(count >> 32);
        out->raw.count = (unsigned int)count;
        timestamp = timer_clock_nominal(count, hz, X70_TIMER_CLOCK_HZ);
        previous = x70_timer_clock_state.last_timestamp;
        if (x70_timer_clock_state.has_last && timestamp - previous > 0x7fffffffu) continue;
        if (!__sync_bool_compare_and_swap(&x70_timer_clock_state.last_timestamp, previous, timestamp))
            continue;
        x70_timer_clock_state.has_last = 1;
        x70_timer_clock_state.direction = 1;
        out->timestamp = timestamp;
        out->direction = 1;
        return 0;
    }
    return -4;
}

#include "timer_clock.h"
#include <assert.h>

#define COUNTS_PER_TICK 3000u

/* The modeled timer advances in reload periods. The kernel tick word adds 10
 * per period (kernel_timer_tick), so one tick unit is 3000 counts. */
static unsigned int absolute, reload = 30000, control = 0x23;
static int direction = 1, frozen;
static int read_raw(struct timer_clock_raw *raw)
{
    unsigned int period = absolute / reload, phase = absolute % reload;
    *raw = (struct timer_clock_raw){period * 10u,
        direction > 0 ? phase : reload - phase, reload, control};
    if (!frozen) absolute += 13;
    return 0;
}

/* Raw samples copied from a recording on a camera (ring records
 * 62 and 63 output-callback clocks). Calibration uses five same-tick counts. */
static const struct timer_clock_raw replay_script[] = {
    {1848810, 1000, 30000, 0x23}, {1848810, 2000, 30000, 0x23},
    {1848810, 3000, 30000, 0x23}, {1848810, 4000, 30000, 0x23},
    {1848810, 5000, 30000, 0x23},
    {1848810, 11894, 30000, 0x23}, {1848830, 6908, 30000, 0x23},
};
static unsigned int replay_next;
static int read_replay(struct timer_clock_raw *raw)
{
    assert(replay_next < sizeof replay_script / sizeof replay_script[0]);
    *raw = replay_script[replay_next++];
    return 0;
}

int main(void)
{
    struct timer_clock_state state = {0};
    struct timer_clock_sample sample;
    unsigned int before;
    assert(sizeof state == 48);
    assert(timer_clock_read(&state, read_raw, 0u, &sample) == -1); /* Unconfigured tick unit. */
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == 0);
    assert(sample.direction == 1 && state.before.count < state.after.count);
    before = sample.timestamp;
    absolute += reload * 3;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == 0);
    assert(sample.timestamp - before == reload * 3 + 26);
    absolute = 0xfffffff0u;
    state.has_last = 0;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == 0);
    before = sample.timestamp;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == 0);
    assert(sample.timestamp - before == 26); /* full timestamp wrap */
    control = 0x63;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == -3);
    state = (struct timer_clock_state){0};
    control = 0x23; absolute = 0; direction = -1;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == 0);
    assert(sample.direction == -1 && state.before.count > state.after.count);
    before = sample.timestamp;
    absolute += reload;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == 0);
    assert(sample.timestamp - before == reload + 26);
    absolute -= reload * 2;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == -4);
    assert(sample.timestamp == 0 && sample.raw.reload == reload);
    state = (struct timer_clock_state){0}; frozen = 1;
    assert(timer_clock_read(&state, read_raw, COUNTS_PER_TICK, &sample) == -2);

    /* Camera capture: callbacks at tick 1848810 count 11894 and tick 1848830
     * count 6908 are 55014 counts apart (18.338 ms). The former tick * 30000
     * composition gave 595014 counts, about ten times too long. */
    state = (struct timer_clock_state){0};
    replay_next = 0;
    assert(timer_clock_read(&state, read_replay, COUNTS_PER_TICK, &sample) == 0);
    assert(sample.direction == 1 && sample.timestamp == 1848830u * COUNTS_PER_TICK + 6908u);
    assert(sample.raw.tick == 1848830u && sample.raw.count == 6908u);
    assert(replay_next == sizeof replay_script / sizeof replay_script[0]);
    assert((1848830u * COUNTS_PER_TICK + 6908u) - (1848810u * COUNTS_PER_TICK + 11894u) == 55014u);

    /* XP5 counter conversion: floor(count * 3 MHz / hz) modulo 2^32. */
    assert(timer_clock_nominal(24000000ull, 24000000ull, 3000000u) == 3000000u);
    assert(timer_clock_nominal(24000007ull, 24000000ull, 3000000u) == 3000000u);
    assert(timer_clock_nominal(24000008ull, 24000000ull, 3000000u) == 3000001u);
    assert(timer_clock_nominal(1000000000ull, 1000000000ull, 3000000u) == 3000000u);
    /* 2^40 counts at 24 MHz: 137438953472 nominal counts, low word 0. */
    assert(timer_clock_nominal(1ull << 40, 24000000ull, 3000000u) == 0u);
    assert(timer_clock_nominal((1ull << 40) + 8ull, 24000000ull, 3000000u) == 1u);
    /* Near 2^64 the result is still the exact scaled value modulo 2^32. */
    assert(timer_clock_nominal(0xffffffffffffffffull, 24000000ull, 3000000u)
           == (unsigned int)((unsigned __int128)0xffffffffffffffffull * 3000000u / 24000000u));

    /* A physical X-E5 1.12 reads CNTFRQ_EL0 as 0: the XP5 reader counts at
     * the 9.8 MHz fallback instead of refusing; a set frequency is kept. */
    assert(timer_clock_counter_hz(0ull, 9800000ull) == 9800000ull);
    assert(timer_clock_counter_hz(24000000ull, 9800000ull) == 24000000ull);
    assert(timer_clock_counter_hz(1000000000ull, 9800000ull) == 1000000000ull);
    assert(timer_clock_nominal(9800000ull, timer_clock_counter_hz(0ull, 9800000ull),
                               3000000u) == 3000000u);
    return 0;
}

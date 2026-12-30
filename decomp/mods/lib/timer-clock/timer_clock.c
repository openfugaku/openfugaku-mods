#include "timer_clock.h"

/* floor(count * nominal_hz / hz) modulo 2^32: q * nominal_hz wraps modulo
 * 2^64 without changing the low word, and r * nominal_hz < 2^64. */
unsigned int timer_clock_nominal(unsigned long long count, unsigned long long hz,
                                 unsigned int nominal_hz)
{
    unsigned long long q = count / hz, r = count % hz;
    return (unsigned int)(q * nominal_hz + r * nominal_hz / hz);
}

unsigned long long timer_clock_counter_hz(unsigned long long architectural_hz,
                                          unsigned long long fallback_hz)
{
    return architectural_hz ? architectural_hz : fallback_hz;
}

static int same_mode(const struct timer_clock_raw *a, const struct timer_clock_raw *b)
{
    return a->reload && a->reload == b->reload && a->control == b->control &&
           a->count <= a->reload && b->count <= b->reload;
}
static unsigned int compose(const struct timer_clock_raw *raw, int direction,
                            unsigned int counts_per_tick)
{
    return raw->tick * counts_per_tick +
        (direction > 0 ? raw->count : raw->reload - raw->count);
}
static int calibrate(struct timer_clock_state *state, timer_clock_reader read,
                     struct timer_clock_sample *out)
{
    struct timer_clock_raw a = {0}, b = {0};
    unsigned int attempts, agreements = 0;
    int result, direction = 0;
    if (__sync_lock_test_and_set(&state->calibrating, 1)) return -5;
    result = read(&a);
    out->raw = a;
    for (attempts = 0; !result && attempts < 128 && agreements < 4; ++attempts) {
        int next;
        unsigned int movement;
        result = read(&b);
        out->raw = b;
        if (result) break;
        if (same_mode(&a, &b) && a.tick == b.tick && a.count != b.count) {
            next = b.count > a.count ? 1 : -1;
            movement = next > 0 ? b.count - a.count : a.count - b.count;
            if (movement < a.reload / 2u) {
                if (agreements && !same_mode(&state->before, &b)) {
                    agreements = 0;
                    direction = 0;
                }
                if (direction && direction != next) { result = -2; break; }
                direction = next;
                if (!agreements) state->before = a;
                state->after = b;
                ++agreements;
            }
        }
        a = b;
    }
    if (!result && agreements != 4) result = -2;
    if (!result) {
        __sync_synchronize();
        state->direction = direction;
    }
    __sync_lock_release(&state->calibrating);
    return result;
}

int timer_clock_read(struct timer_clock_state *state, timer_clock_reader read,
                    unsigned int counts_per_tick, struct timer_clock_sample *out)
{
    struct timer_clock_raw a = {0}, b = {0};
    unsigned int attempt, timestamp, previous;
    int result;
    out->timestamp = 0;
    out->direction = 0;
    out->raw = (struct timer_clock_raw){0};
    if (!counts_per_tick) return -1;
    if (!state->direction && (result = calibrate(state, read, out))) return result;
    for (attempt = 0; attempt < 8; ++attempt) {
        result = read(&a);
        out->raw = a;
        if (result) return result;
        result = read(&b);
        out->raw = b;
        if (result) return result;
        if (!same_mode(&a, &b) || !same_mode(&state->after, &b)) return -3;
        timestamp = compose(&b, state->direction, counts_per_tick);
        if (timestamp - compose(&a, state->direction, counts_per_tick) > 0x7fffffffu) continue;
        previous = state->last_timestamp;
        if (state->has_last && timestamp - previous > 0x7fffffffu) continue;
        if (!__sync_bool_compare_and_swap(&state->last_timestamp, previous, timestamp)) continue;
        state->has_last = 1;
        out->timestamp = timestamp;
        out->direction = state->direction;
        return 0;
    }
    return -4;
}

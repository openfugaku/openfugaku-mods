/* Wrap-safe arithmetic on unsigned millisecond or tick clocks. Pure: the
 * caller reads its clock and passes the values in.
 *
 * Stamps and deadlines are points on a clock that wraps modulo 2^32 (or a
 * narrower mask for packed stamps). Two rules hold everywhere:
 *
 *  - A stamp newer than `now` has waited 0. Another task can stamp a post
 *    after the caller read its clock, and a raw `now - stamp` then reads
 *    as about 2^32 (kit 152: a step posted 1 ms after the read latched
 *    STEP_NOT_RUN as 65.5 s overdue; kit 152b: the glyph job the same way).
 *  - Points are compared through their signed difference, so the clock
 *    may wrap between them (the XPP touch clock wraps after ~24 minutes).
 *
 * Any two points compared must be less than half the clock's range apart:
 * 2^31 ms is about 24.8 days. An older stamp reads as newer than `now`, and
 * so as not having waited.
 *
 * lib/focal and lib/menu measure time only through these helpers;
 * tests/test_raw_time_subtraction.py refuses a raw subtraction of clock
 * values there. */
#ifndef FM_ELAPSED_H
#define FM_ELAPSED_H

#include <stdint.h>

/* now - then as a signed distance: negative when `then` is after `now`. */
static inline int32_t FM_Elapsed_difference(uint32_t now, uint32_t then)
{
    return (int32_t)(now - then);
}

/* How long since `stamp` at `now`; 0 for a stamp newer than `now`. */
static inline uint32_t FM_Elapsed_since(uint32_t now, uint32_t stamp)
{
    const int32_t elapsed = FM_Elapsed_difference(now, stamp);
    return elapsed < 0 ? 0u : (uint32_t)elapsed;
}

/* FM_Elapsed_since for stamps kept in the low bits of a word: `mask` is
 * 2^n - 1 and both values are taken modulo 2^n. */
static inline uint32_t FM_Elapsed_sinceMasked(uint32_t now, uint32_t stamp, uint32_t mask)
{
    const uint32_t elapsed = (now - stamp) & mask;
    return elapsed > mask / 2u ? 0u : elapsed;
}

/* `stamp` has waited at least `wait` at `now`. */
static inline int FM_Elapsed_waited(uint32_t now, uint32_t stamp, uint32_t wait)
{
    return FM_Elapsed_since(now, stamp) >= wait;
}

/* The point `wait` after `start`. */
static inline uint32_t FM_Elapsed_deadline(uint32_t start, uint32_t wait)
{
    return start + wait;
}

/* `deadline` has come at `now`. */
static inline int FM_Elapsed_reached(uint32_t now, uint32_t deadline)
{
    return FM_Elapsed_difference(now, deadline) >= 0;
}

/* Time left until `deadline` at `now`; 0 once it has come. */
static inline uint32_t FM_Elapsed_remaining(uint32_t now, uint32_t deadline)
{
    return FM_Elapsed_since(deadline, now);
}

/* What is left of a `wait` once `elapsed` of it has passed; 0 past it. */
static inline uint32_t FM_Elapsed_remainder(uint32_t elapsed, uint32_t wait)
{
    return elapsed >= wait ? 0u : wait - elapsed;
}

/* Time left of a `wait` begun at `stamp`; the whole wait for a stamp newer
 * than `now`. */
static inline uint32_t FM_Elapsed_left(uint32_t now, uint32_t stamp, uint32_t wait)
{
    return FM_Elapsed_remainder(FM_Elapsed_since(now, stamp), wait);
}

/* The same 32-bit millisecond clock carried as a double (Focal's frame
 * clock). Its values wrap at 2^32 like the clock itself, so a difference is
 * taken modulo 2^32 into [-2^31, 2^31). */
#define FM_ELAPSED_CLOCK_RANGE 4294967296.0
#define FM_ELAPSED_CLOCK_HALF 2147483648.0

/* now - then on the double clock: negative when `then` is after `now`. */
static inline double FM_Elapsed_differenceMs(double now, double then)
{
    double difference = now - then;
    if (difference >= FM_ELAPSED_CLOCK_HALF) difference -= FM_ELAPSED_CLOCK_RANGE;
    else if (difference < -FM_ELAPSED_CLOCK_HALF) difference += FM_ELAPSED_CLOCK_RANGE;
    return difference;
}

/* How long since `stamp` on the double clock; 0 for a stamp newer than
 * `now`. */
static inline double FM_Elapsed_sinceMs(double now, double stamp)
{
    const double elapsed = FM_Elapsed_differenceMs(now, stamp);
    return elapsed < 0.0 ? 0.0 : elapsed;
}

#endif

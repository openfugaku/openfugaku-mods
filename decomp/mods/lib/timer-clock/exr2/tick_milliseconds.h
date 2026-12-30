#ifndef TICK_MILLISECONDS_H
#define TICK_MILLISECONDS_H

#define TICK_MS 10u               /* one timer0 period: the tick word's step */
#define TIMER_COUNTS_PER_MS 3000u /* 30,000 counts a period, counting up */

struct tick_sample { unsigned int tick, count; };

/* The millisecond clock: the tick word plus the part of the period timer0 has
 * counted. Between the timer's reload and the tick interrupt (masked) the
 * count has restarted and the tick word has not moved, so the sum is up to one
 * period short: the latest time any caller has had stands until the tick
 * catches up. A larger step back is a restarted tick word, and is followed.
 *
 * `latest` belongs to one core, in its cached memory. `replace` stores `now`
 * over `seen` in one attempt and says whether it did. There is no loop and no
 * lock, so a task or interrupt never waits here for another. A store that was
 * refused because another caller moved the clock gives that caller's time if
 * it is later. If stores were always refused, the clock would still run; only
 * the step back of up to one period around a masked tick would show. */
static inline unsigned int tick_milliseconds(
    volatile unsigned int *latest, struct tick_sample (*sample)(void),
    int (*replace)(volatile unsigned int *word, unsigned int seen, unsigned int now))
{
    const unsigned int seen = *latest;
    const struct tick_sample at = sample();
    const unsigned int part = at.count / TIMER_COUNTS_PER_MS;
    const unsigned int now = at.tick + (part < TICK_MS ? part : TICK_MS - 1u);
    unsigned int newer;
    if (seen - now < TICK_MS) return seen;
    if (replace(latest, seen, now)) return now;
    newer = *latest;
    return (int)(newer - now) > 0 ? newer : now;
}

#endif

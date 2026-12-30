/* A seeded, deterministic interleaving of camera tasks for host checks.
 *
 * Each scenario models the tasks that share state (the UI task, the
 * timer task, UILIB, an input task) as small programs of atomic actions. An
 * action is one call into the code under test, or one clock read whose value
 * the task uses in a later action, as the camera code does. The schedule
 * picks the next task and how far the virtual clock moves before each
 * action, from a seed: a failing seed replays exactly.
 *
 * The camera's tasks preempt one another between any two such actions (the
 * X-E2S runs one core with priority preemption), so every order the schedule
 * reaches is one the camera can take. */
#ifndef FM_INTERLEAVE_H
#define FM_INTERLEAVE_H

#include <stdint.h>

struct FM_Interleave {
    uint64_t state;
    uint32_t clock; /* virtual milliseconds; wraps like the camera's */
    uint32_t seed;
};

static inline uint32_t FM_Interleave_next(struct FM_Interleave *s)
{
    /* xorshift64*: small, fast and the same on every host. */
    s->state ^= s->state >> 12;
    s->state ^= s->state << 25;
    s->state ^= s->state >> 27;
    return (uint32_t)((s->state * 2685821657736338717ull) >> 32);
}

/* Starts the clock at `clock`; scenarios start some seeds just before the
 * 32-bit wrap. */
static inline void FM_Interleave_init(struct FM_Interleave *s, uint32_t seed, uint32_t clock)
{
    s->seed = seed;
    s->state = 0x9E3779B97F4A7C15ull ^ ((uint64_t)seed << 1 | 1u);
    s->clock = clock;
    (void)FM_Interleave_next(s);
}

/* 0 .. n - 1. */
static inline uint32_t FM_Interleave_below(struct FM_Interleave *s, uint32_t n)
{
    return n ? FM_Interleave_next(s) % n : 0u;
}

/* True `per_mille` times in a thousand. */
static inline int FM_Interleave_chance(struct FM_Interleave *s, uint32_t per_mille)
{
    return FM_Interleave_below(s, 1000u) < per_mille;
}

/* Moves the clock by 0 .. most milliseconds and returns the new time. */
static inline uint32_t FM_Interleave_advance(struct FM_Interleave *s, uint32_t most)
{
    s->clock += FM_Interleave_below(s, most + 1u);
    return s->clock;
}

/* A clock start for seed `seed`: most seeds start near boot, every fourth a
 * few seconds before the 32-bit clock wraps. */
static inline uint32_t FM_Interleave_start(uint32_t seed)
{
    return seed % 4u == 3u ? 0u - 5000u - seed % 997u : 1000u + seed % 997u;
}

#endif

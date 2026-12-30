#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include "fm_live_schedule.h"

static struct FM_LiveStep step(struct FM_LiveSchedule *s, unsigned int stock, unsigned int tick,
                               const struct FM_LiveJob *result)
{
    return FM_LiveSchedule_step(s, stock, tick, 1, 0, 0, 0, result, 1, FM_LIVE_RESTORE_NONE);
}

static void cadence(unsigned int planes, unsigned int slots, unsigned int period_tenths)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, planes);
    struct FM_LiveJob complete = {.plane = FM_LIVE_NO_PLANE};
    unsigned int last_shown = 0, seen = 0;
    for (unsigned int i = 0; i < 301; ++i) {
        unsigned int stock = 1 + i % slots;
        unsigned int tick = i * period_tenths / 100;
        struct FM_LiveStep out = step(&s, stock, tick,
            complete.plane != FM_LIVE_NO_PLANE ? &complete : 0);
        complete = out.job;
        if (i) assert(out.complete == 1 + (i - 1) % slots);
        if (out.fresh) {
            assert(out.front < planes);
            if (seen) assert(s.sequence - last_shown == (planes == 5 ? 1u : 2u));
            last_shown = s.sequence;
            ++seen;
        }
        if (out.job.plane != FM_LIVE_NO_PLANE) {
            assert(out.job.plane != out.front);
            assert(!(s.retired & (1u << out.job.plane)) ||
                   s.sequence - s.retire[out.job.plane] >= FM_LIVE_RETIRE_FRAMES);
        }
    }
    assert(seen == (planes == 5 ? 299 : 150));
}

/* Stock stages the first free buffer of its pool, so a buffer held by another
 * client lengthens the ring. Every length keeps the late-copy margin. */
static void long_rings(void)
{
    for (unsigned int slots = 4; slots <= FM_LIVE_MAX_RING; ++slots) {
        struct FM_LiveSchedule s;
        FM_LiveSchedule_init(&s, 5);
        struct FM_LiveJob job = {.plane = FM_LIVE_NO_PLANE};
        for (unsigned int i = 0; i <= 2 * slots; ++i)
            job = step(&s, 1 + i % slots, i * 2, 0).job;
        assert(s.ring_length == slots && job.copy_ring == slots);
        assert(FM_LiveSchedule_canCopy(&job, s.sequence + 1, job.tick + 2));
    }
}

static void repeated_hooks(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 5);
    struct FM_LiveJob complete = {.plane = FM_LIVE_NO_PLANE};
    unsigned int repeated = 0;
    for (unsigned int hook = 0; hook < 300; ++hook) {
        unsigned int time_tenths = hook * 10000 / 60;
        unsigned int stock = 1 + time_tenths / 183 % 4;
        unsigned int previous = s.stock, sequence = s.sequence, front = s.front;
        int changed = previous && stock != previous;
        int ready = complete.plane != FM_LIVE_NO_PLANE;
        struct FM_LiveStep out = FM_LiveSchedule_step(&s, stock, time_tenths / 100,
            1, 0, 0, 0, ready ? &complete : 0, changed || !ready, FM_LIVE_RESTORE_NONE);
        if (changed) {
            assert(out.complete == previous && s.sequence == sequence + 1);
            assert(out.fresh == ready && out.job.plane != FM_LIVE_NO_PLANE);
            complete = out.job;
        } else {
            assert(!out.complete && !out.fresh && out.job.plane == FM_LIVE_NO_PLANE);
            assert(s.sequence == sequence && s.front == front);
            if (previous) ++repeated;
        }
    }
    assert(repeated > 10);
}

static void lifecycle(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 5);
    assert(!step(&s, 1, 0, 0).complete);
    struct FM_LiveJob job = step(&s, 2, 2, 0).job;
    assert(FM_LiveSchedule_canCopy(&job, s.sequence, 2));
    assert(!FM_LiveSchedule_canCopy(&job, s.sequence, 3));
    assert(!FM_LiveSchedule_canCopy(&job, s.sequence + 1, 2));
    struct FM_LiveStep out = step(&s, 3, 4, &job);
    assert(out.fresh);
    unsigned int front = out.front;
    job = out.job;
    out = step(&s, 4, 20, &job);
    assert(out.front == front && !out.fresh && !out.complete);
    out = step(&s, 0, 21, 0);
    assert(out.front == FM_LIVE_NO_PLANE && !FM_LiveSchedule_drained(&s));
    assert(!step(&s, 3, 23, &job).complete);
    assert(!step(&s, 2, 25, &job).fresh);
    assert(s.retired & (1u << front));
    FM_LiveSchedule_step(&s, 1, 27, 0, 0, 0, 0, 0, 1, FM_LIVE_RESTORE_NONE);
    FM_LiveSchedule_step(&s, 2, 27, 0, 0, 0, 0, 0, 1, FM_LIVE_RESTORE_NONE);
    assert(FM_LiveSchedule_drained(&s));
    FM_LiveSchedule_init(&s, 2);
    step(&s, 1, 0, 0);
    assert(step(&s, 2, 2, 0).job.plane == FM_LIVE_NO_PLANE);
}

static void neutral_hold(void)
{
    struct FM_LiveSchedule s;
    struct FM_LiveStep out;
    FM_LiveSchedule_init(&s, 5);
    out = FM_LiveSchedule_step(&s, 1, 0, 1, 42, 0, 0, 0, 1, FM_LIVE_RESTORE_NONE);
    assert(!out.publish_neutral);
    out = FM_LiveSchedule_step(&s, 2, 2, 1, 42, 0, 0, 0, 1, FM_LIVE_RESTORE_NONE);
    assert(!out.job.revision && out.job.plane != FM_LIVE_NO_PLANE && !out.publish_neutral);
    struct FM_LiveJob job = out.job;
    out = FM_LiveSchedule_step(&s, 3, 4, 1, 42, 0, 0, &job, 1, FM_LIVE_RESTORE_NONE);
    assert(out.fresh && out.publish_neutral == 42);
    unsigned int front = out.front;
    for (unsigned int i = 5; i <= 20; ++i) {
        out = FM_LiveSchedule_step(&s, i % 4 + 1, i, 1, 42, 42, 5, 0, 1, FM_LIVE_RESTORE_NONE);
        assert(out.front == front && out.job.plane == FM_LIVE_NO_PLANE);
    }
    out = FM_LiveSchedule_step(&s, 2, 21, 1, 42, 42, 5, 0, 1, FM_LIVE_RESTORE_NONE);
    assert(out.job.revision == 1);
    job = out.job;
    out = FM_LiveSchedule_step(&s, 3, 23, 2, 42, 42, 5, &job, 1, FM_LIVE_RESTORE_NONE);
    assert(!out.fresh && out.job.revision == 2 && !out.publish_neutral);
    job = out.job;
    out = FM_LiveSchedule_step(&s, 4, 25, 2, 42, 42, 5, &job, 1, FM_LIVE_RESTORE_NONE);
    assert(out.fresh && out.front != front);
    out = FM_LiveSchedule_step(&s, 1, 27, 3, 43, 42, 5, 0, 1, FM_LIVE_RESTORE_NONE);
    assert(out.publish_neutral == 43 && out.job.plane == FM_LIVE_NO_PLANE);
    out = FM_LiveSchedule_step(&s, 2, 100, 3, 43, 43, 28, 0, 1, FM_LIVE_RESTORE_NONE);
    assert(out.job.plane == FM_LIVE_NO_PLANE);
    for (unsigned int i = 1; i < FM_LIVE_NEUTRAL_FRAMES; ++i) {
        out = FM_LiveSchedule_step(&s, (i + 1) % 4 + 1, 100 + i * 5, 3, 43, 43, 28, 0, 1, FM_LIVE_RESTORE_NONE);
        assert(out.job.plane == FM_LIVE_NO_PLANE);
    }
    out = FM_LiveSchedule_step(&s, 4, 130, 3, 43, 43, 28, 0, 1, FM_LIVE_RESTORE_NONE);
    assert(out.job.revision == 3 && out.front != FM_LIVE_NO_PLANE);
}

static void rollover(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 3);
    s.sequence = UINT_MAX - 1;
    step(&s, 4, UINT_MAX - 3, 0);
    struct FM_LiveJob job = step(&s, 1, UINT_MAX - 1, 0).job;
    assert(job.sequence == UINT_MAX);
    struct FM_LiveStep out = step(&s, 2, 0, &job);
    assert(out.complete == 1 && out.fresh && s.sequence == 0);
    assert(out.job.plane == FM_LIVE_NO_PLANE);
}

static void read_window(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 5);
    unsigned int tick = 0;
    for (unsigned int i = 0; i <= 4; ++i) {
        struct FM_LiveJob job = step(&s, i % 4 + 1, tick, 0).job;
        assert(s.ring_length == (i == 4 ? 4 : 0));
        if (job.plane != FM_LIVE_NO_PLANE) {
            assert(FM_LiveSchedule_canCopy(&job, s.sequence, tick));
            assert(FM_LiveSchedule_canCopy(&job, s.sequence, tick + 1) == (i == 4));
            assert(FM_LiveSchedule_canCopy(&job, s.sequence + 1, tick) == (i == 4));
            assert(!FM_LiveSchedule_canCopy(&job, s.sequence + 2, tick + 4));
        }
        tick += 2;
    }
    const unsigned int shorter[] = {3, 4, 1, 3};
    for (unsigned int i = 0; i < 4; ++i) {
        struct FM_LiveJob job = step(&s, shorter[i], tick, 0).job;
        assert(s.ring_length == (i == 3 ? 3 : 0));
        /* The first repeat at distance three already bounds the copy. */
        assert(job.copy_ring == 3);
        assert(FM_LiveSchedule_canCopy(&job, s.sequence, tick + 3));
        assert(!FM_LiveSchedule_canCopy(&job, s.sequence + 1, tick + 3));
        tick += 5;
    }
    FM_LiveSchedule_resetRing(&s);
    for (unsigned int i = 0; i < 5; ++i) {
        struct FM_LiveJob job = step(&s, i % 2 + 1, tick, 0).job;
        assert(s.ring_length == (i >= 2 ? 2 : 0));
        assert(!FM_LiveSchedule_canCopy(&job, s.sequence, tick + 1));
        tick += 2;
    }
    tick += FM_LIVE_GAP_TICKS;
    assert(!step(&s, 3, tick, 0).complete && s.ring_length == 0);
}

static void restore_video(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 5);
    step(&s, 1, 0, 0);
    struct FM_LiveJob job = step(&s, 2, 2, 0).job;
    struct FM_LiveStep out = step(&s, 3, 4, &job);
    assert(out.fresh);
    unsigned int front = out.front;
    for (unsigned int i = 1; i < 10; ++i) {
        out = FM_LiveSchedule_step(&s, (2 + i) % 4 + 1, 4 + i * 2, 0, 0, 0, 0, 0, 1,
                                   FM_LIVE_RESTORE_WAIT);
        assert(out.front == front && !out.restored && !out.fresh &&
               out.job.plane == FM_LIVE_NO_PLANE);
    }
    for (unsigned int i = 0; i <= 8; ++i) {
        out = FM_LiveSchedule_step(&s, (12 + i) % 4 + 1, 24 + i * 2, 0, 0, 0, 24, 0, 1,
                                   FM_LIVE_RESTORE_PUBLISHED);
        assert(out.restored == (i == 8));
        assert(out.front == (i == 8 ? FM_LIVE_NO_PLANE : front));
        assert(!FM_LiveSchedule_drained(&s));
    }
    /* A menu can keep the same stock base for several hooks. Do not release
     * the pending scanout until three distinct replacements have passed. */
    for (unsigned int tick = 41; tick <= 45; ++tick) {
        FM_LiveSchedule_step(&s, 1, tick, 0, 0, 0, 0, 0, 1, FM_LIVE_RESTORE_NONE);
        assert(!FM_LiveSchedule_drained(&s));
    }
    for (unsigned int stock = 2; stock <= 4; ++stock) {
        FM_LiveSchedule_step(&s, stock, 44 + 2 * stock, 0, 0, 0, 0, 0, 1, FM_LIVE_RESTORE_NONE);
        assert(FM_LiveSchedule_drained(&s) == (stock == 4));
    }
    FM_LiveSchedule_init(&s, 5);
    step(&s, 1, 0, 0);
    job = step(&s, 2, 2, 0).job;
    assert(step(&s, 3, 4, &job).fresh);
    out = FM_LiveSchedule_step(&s, 0, 5, 0, 0, 0, 0, 0, 1, FM_LIVE_RESTORE_WAIT);
    assert(out.front == FM_LIVE_NO_PLANE && !out.restored && !FM_LiveSchedule_drained(&s));
}

static void reject_frames(unsigned int count)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 5);
    step(&s, 1, 0, 0);
    struct FM_LiveJob job = step(&s, 2, 2, 0).job;
    struct FM_LiveStep out = step(&s, 3, 4, &job);
    assert(out.fresh);
    unsigned int front = out.front;
    for (unsigned int i = 1; i <= count; ++i) {
        if (i <= 3) {
            assert(FM_LiveSchedule_holdRejected(&s));
            assert(s.front == front && !s.stock && !s.ring_length);
        } else {
            assert(!FM_LiveSchedule_holdRejected(&s));
            assert(step(&s, 0, 4 + 2 * i, 0).front == FM_LIVE_NO_PLANE);
            assert(!FM_LiveSchedule_drained(&s));
        }
    }
    assert(!step(&s, 4, 6 + 2 * count, 0).complete);
    assert(!s.rejected);
    job = step(&s, 1, 8 + 2 * count, 0).job;
    assert(job.source == 4 && job.plane != front);
}

static void late_completion(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 5);
    for (unsigned int i = 0; i <= 5; ++i)
        step(&s, i % 5 + 1, i * 2, 0);
    assert(s.ring_length == 5);
    struct FM_LiveJob late = step(&s, 2, 12, 0).job;
    s.occupied = 1u << late.plane;
    struct FM_LiveJob pending = step(&s, 3, 14, 0).job;
    assert(late.ring_length == 5 && s.sequence - late.sequence == 1);
    assert(FM_LiveSchedule_canCopy(&late, s.sequence, 14));
    assert(pending.plane != FM_LIVE_NO_PLANE && pending.plane != late.plane);

    s.occupied = 1u << pending.plane;
    struct FM_LiveStep out = step(&s, 4, 16, &late);
    assert(out.fresh && out.front == late.plane);
    assert(!FM_LiveSchedule_canCopy(&late, s.sequence, 16));
    assert(out.job.plane != pending.plane && out.job.plane != late.plane);
    out = step(&s, 5, 18, &pending);
    assert(out.fresh && out.front == pending.plane);
    out = step(&s, 1, 20, &late);
    assert(!out.fresh && out.front == pending.plane);
}

static void shrink_lease(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 5);
    step(&s, 1, 0, 0);
    struct FM_LiveJob job = step(&s, 2, 2, 0).job;
    job.plane = 4;
    assert(step(&s, 3, 4, &job).front == 4);
    s.count = 3;
    assert(step(&s, 4, 6, 0).front == 4);
    job = step(&s, 1, 8, 0).job;
    assert(job.plane < 3 && !FM_LiveSchedule_planesDrained(&s, 3));
    assert(step(&s, 2, 10, &job).front < 3);
    assert(!FM_LiveSchedule_planesDrained(&s, 3));
    step(&s, 3, 12, 0);
    step(&s, 4, 14, 0);
    assert(!FM_LiveSchedule_planesDrained(&s, 3));
    step(&s, 1, 16, 0);
    assert(FM_LiveSchedule_planesDrained(&s, 3));
    assert(!FM_LiveSchedule_drained(&s));
}

static void delayed_cadence(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 6);
    struct FM_LiveJob jobs[2];
    unsigned int ready_at[2] = {0, 0};
    unsigned int time = 0, worker_free_at = 0, deferred = 0;
    const unsigned int intervals[] = {17, 19, 16, 20};
    for (unsigned int i = 0; i < 160; ++i) {
        int ready = -1, idle = -1;
        s.occupied = 0;
        for (int j = 0; j < 2; ++j) {
            if (!ready_at[j]) idle = j;
            else if (ready_at[j] <= time && (ready < 0 || jobs[j].sequence < jobs[ready].sequence))
                ready = j;
        }
        for (int j = 0; j < 2; ++j)
            if (ready_at[j] && j != ready) s.occupied |= 1u << jobs[j].plane;
        struct FM_LiveStep out = FM_LiveSchedule_step(&s, i % 4 + 1, time / 10, 1, 0, 0, 0,
            ready < 0 ? 0 : &jobs[ready], idle >= 0, FM_LIVE_RESTORE_NONE);
        unsigned int occupied = s.occupied;
        if (out.result == FM_LIVE_RESULT_DEFERRED) {
            assert(ready >= 0 && idle >= 0 && s.ring_length == 4 && !out.fresh);
            assert(s.sequence - jobs[ready].sequence == 1);
            occupied |= 1u << jobs[ready].plane;
            ++deferred;
        } else if (ready >= 0) {
            assert(out.result == FM_LIVE_RESULT_PUBLISHED && out.fresh);
            if (i > 6) assert(s.sequence - jobs[ready].sequence == 2);
            ready_at[ready] = 0;
            if (idle < 0) idle = ready;
        }

        if (i) {
            assert(out.submit_reason == FM_LIVE_SUBMITTED && idle >= 0);
            assert(!(occupied & (1u << out.job.plane)) && out.job.plane != out.front);
            assert(!(s.retired & (1u << out.job.plane)) ||
                   s.sequence - s.retire[out.job.plane] >= FM_LIVE_RETIRE_FRAMES);
            unsigned int start = worker_free_at > time ? worker_free_at : time;
            unsigned int start_age = start >= time + intervals[i % 4];
            assert(FM_LiveSchedule_canCopy(&out.job, s.sequence + start_age, start / 10));
            worker_free_at = start + (i > 8 && i % 19 == 0 ? 30u : 12u);
            jobs[idle] = out.job;
            ready_at[idle] = worker_free_at;
        }
        if (i > 6) assert(out.fresh);
        time += intervals[i % 4];
    }
    assert(deferred == 1);
}

static void delayed_transitions(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, 6);
    for (unsigned int i = 0; i <= 4; ++i)
        step(&s, i % 4 + 1, i * 2, 0);
    struct FM_LiveJob held = step(&s, 2, 10, 0).job;
    struct FM_LiveStep out = step(&s, 3, 12, &held);
    assert(out.result == FM_LIVE_RESULT_DEFERRED && out.job.plane != held.plane);
    struct FM_LiveJob newer = out.job;

    s.count = 3;
    s.occupied = 1u << newer.plane;
    out = step(&s, 4, 14, &held);
    assert(out.result == FM_LIVE_RESULT_PUBLISHED && out.submit_reason == FM_LIVE_SUBMIT_THROTTLED);
    s.occupied = 0;
    out = step(&s, 1, 16, &newer);
    assert(out.result == FM_LIVE_RESULT_PUBLISHED && out.job.plane < 3);

    s.count = 6;
    held = out.job;
    out = step(&s, 2, 18, &held);
    assert(out.result == FM_LIVE_RESULT_DEFERRED);
    s.occupied = 1u << out.job.plane;
    /* A new source slot breaks the trained ring and invalidates age two. */
    out = FM_LiveSchedule_step(&s, 5, 20, 1, 0, 0, 0, &held, 0, FM_LIVE_RESTORE_NONE);
    assert(out.result == FM_LIVE_RESULT_DROPPED && s.ring_length == 0);
    assert(out.submit_reason == FM_LIVE_SUBMITTED);
    out = FM_LiveSchedule_step(&s, 2, 22, 1, 0, 0, 0, 0, 0, FM_LIVE_RESTORE_NONE);
    assert(out.submit_reason == FM_LIVE_SUBMIT_NO_JOB_SLOT);
    s.occupied = (1u << 6) - 1;
    out = step(&s, 3, 24, 0);
    assert(out.submit_reason == FM_LIVE_SUBMIT_NO_PLANE);
    out = step(&s, 3, 25, 0);
    assert(out.submit_reason == FM_LIVE_SUBMIT_NO_SOURCE);
}

/* Stock frames arrive at a fixed period onto four ring slots while a worker
 * with two job slots takes the oldest posted job. A job takes 17.2 ms and
 * checks its source window every twelfth of that, as the segment loop does.
 * Time is in 1/120 ms so that both the job and its check period are whole. */
enum {
    BURST_UNITS_PER_TICK = 1200, BURST_JOB_UNITS = 2064, BURST_CHECK_UNITS = 172,
    BURST_FRAMES = 200, BURST_SLOTS = 2,
};
enum { SLOT_IDLE, SLOT_POSTED, SLOT_WORKING, SLOT_READY };

struct burst_slot {
    struct FM_LiveJob frame;
    int state, counted;
};

struct burst_result {
    unsigned int abandoned, finished, rebounds, starts, warmup;
};

static int oldest_posted(const struct burst_slot slots[BURST_SLOTS])
{
    int oldest = -1;
    for (int slot = 0; slot < BURST_SLOTS; ++slot) {
        if (slots[slot].state != SLOT_POSTED) continue;
        if (oldest < 0 ||
            (int)(slots[slot].frame.sequence - slots[oldest].frame.sequence) < 0)
            oldest = slot;
    }
    return oldest;
}

static struct burst_result late_binding_burst(unsigned int period, int rebind)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, FM_LIVE_MAX_PLANES);
    struct burst_slot slots[BURST_SLOTS] = {{.state = SLOT_IDLE}, {.state = SLOT_IDLE}};
    struct FM_LiveJob latest = {.plane = FM_LIVE_NO_PLANE};
    struct burst_result result = {0};
    unsigned int time = 0, next_stock = 0, arrivals = 0, check = 0, deadline = 0;
    int working = -1;
    while (arrivals < BURST_FRAMES || working >= 0 || oldest_posted(slots) >= 0) {
        unsigned int next;
        if (arrivals >= BURST_FRAMES && working >= 0) next = check;
        else if (arrivals >= BURST_FRAMES) next = time; /* a posted job starts now */
        else if (working >= 0 && (int)(check - next_stock) < 0) next = check;
        else next = next_stock;
        time = next;
        if (arrivals < BURST_FRAMES && time == next_stock) {
            unsigned int stock = 1 + arrivals % 4;
            unsigned int tick = time / BURST_UNITS_PER_TICK;
            int ready = -1, idle = -1;
            for (int slot = 0; slot < BURST_SLOTS; ++slot) {
                if (slots[slot].state == SLOT_IDLE) {
                    if (idle < 0) idle = slot;
                } else if (slots[slot].state == SLOT_READY) {
                    ready = slot;
                }
            }
            s.occupied = 0;
            for (int slot = 0; slot < BURST_SLOTS; ++slot)
                if (slots[slot].state != SLOT_IDLE && slot != ready)
                    s.occupied |= 1u << slots[slot].frame.plane;
            struct FM_LiveStep out = FM_LiveSchedule_step(&s, stock, tick, 1, 0, 0, 0,
                ready >= 0 ? &slots[ready].frame : 0, idle >= 0, FM_LIVE_RESTORE_NONE);
            if (out.complete)
                latest = (struct FM_LiveJob){
                    out.complete, s.sequence, tick, 0, 0, FM_LIVE_NO_PLANE, s.ring_length,
                    (unsigned char)FM_LiveSchedule_copyRing(&s),
                };
            if (ready >= 0 && out.result != FM_LIVE_RESULT_DEFERRED) {
                slots[ready].state = SLOT_IDLE;
                idle = ready;
            }
            if (out.job.plane != FM_LIVE_NO_PLANE) {
                int target = idle >= 0 ? idle : ready;
                assert(target >= 0);
                slots[target].frame = out.job;
                slots[target].state = SLOT_POSTED;
            }
            next_stock += period;
            ++arrivals;
        }
        int start = working < 0 ? oldest_posted(slots) : -1;
        if (start >= 0) {
            slots[start].state = SLOT_WORKING;
            /* Jobs from before the four-slot ring is measured say nothing
             * about the cadence; keep them out of the counts. */
            slots[start].counted = s.ring_length == 4;
            working = start;
            ++result.starts;
            if (rebind && FM_LiveSchedule_rebind(&slots[start].frame, &latest))
                ++result.rebounds;
            deadline = time + BURST_JOB_UNITS;
            check = time;
        }
        if (working >= 0 && time == check) {
            struct FM_LiveJob *job = &slots[working].frame;
            int counted = slots[working].counted;
            if (!FM_LiveSchedule_canCopy(job, s.sequence, time / BURST_UNITS_PER_TICK)) {
                slots[working].state = SLOT_IDLE;
                working = -1;
                if (counted) ++result.abandoned; else ++result.warmup;
            } else if (time == deadline) {
                slots[working].state = SLOT_IDLE;
                working = -1;
                if (counted) ++result.finished; else ++result.warmup;
            } else {
                check += BURST_CHECK_UNITS; /* the last check lands on the deadline */
            }
        }
        assert(result.starts < 100000);
    }
    return result;
}

static void late_binding(void)
{
    /* 18.3 ms leaves the worker idle before each frame; 15.6 ms queues a job
     * behind the running one, as the lens drive does. The counts come from
     * this model, not from the camera. */
    const unsigned int periods[] = {2196, 1872};
    const unsigned int expected[2][2] = {{0, 0}, {129, 0}};
    for (unsigned int i = 0; i < 2; ++i) {
        for (int rebind = 0; rebind < 2; ++rebind) {
            struct burst_result burst = late_binding_burst(periods[i], rebind);
            printf("late-binding-burst %.1f ms rebind %d: started %u abandoned %u"
                   " finished %u rebounds %u warmup %u\n", periods[i] / 120.0, rebind,
                   burst.starts, burst.abandoned, burst.finished, burst.rebounds,
                   burst.warmup);
            if (i == 0) assert(burst.abandoned == 0);
            else if (!rebind) assert(burst.abandoned == expected[i][rebind]);
            else {
                assert(burst.abandoned <= 2);
                assert(burst.rebounds > 50);
            }
        }
    }
    fflush(stdout);
}

/* Autofocus adds a fifth slot to a measured four-slot ring. The relearn
 * clears ring_length, but jobs keep the four-slot copy margin; after
 * FM_LIVE_COPY_WINDOW stagings without a shorter repeat the margin grows. */
static void af_ring_growth(void)
{
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, FM_LIVE_MAX_PLANES);
    unsigned int tick = 0, base = 0;
    for (unsigned int i = 0; i < 12; ++i, tick += 2) step(&s, i % 4 + 1, tick, 0);
    assert(s.ring_length == 4 && FM_LiveSchedule_copyRing(&s) == 4);
    for (unsigned int i = 0; i < 40; ++i, tick += 2) {
        struct FM_LiveJob job = step(&s, base % 5 + 1, tick, 0).job;
        ++base;
        assert(s.ring_length == 0 || s.ring_length == 4 || s.ring_length == 5);
        unsigned int ring = FM_LiveSchedule_copyRing(&s);
        assert(ring == 4 || ring == 5);
        if (i < FM_LIVE_COPY_WINDOW) assert(ring == 4);
        if (i >= FM_LIVE_COPY_WINDOW + 5) assert(ring == 5);
        if (job.plane == FM_LIVE_NO_PLANE) continue;
        assert(job.copy_ring == ring);
        /* One more staging interval, at any tick. */
        assert(FM_LiveSchedule_canCopy(&job, s.sequence + 1, tick + 3));
        assert(!FM_LiveSchedule_canCopy(&job, s.sequence + 2, tick + 5));
    }
    /* A shorter ring (menu opens) takes effect at its first repeat. */
    const unsigned int menu[] = {1, 2, 3, 1};
    struct FM_LiveJob job = {0};
    for (unsigned int i = 0; i < 4; ++i, tick += 5) job = step(&s, menu[i], tick, 0).job;
    assert(job.copy_ring == 3 && !FM_LiveSchedule_canCopy(&job, s.sequence + 1, tick));
    /* A gap forgets the margin. */
    tick += FM_LIVE_GAP_TICKS + 1;
    step(&s, 2, tick, 0);
    assert(FM_LiveSchedule_copyRing(&s) == 0);
}

static void rebind_job(const struct FM_LiveJob *before, const struct FM_LiveJob *latest)
{
    struct FM_LiveJob job = *before;
    assert(FM_LiveSchedule_rebind(&job, latest));
    assert(job.source == latest->source && job.sequence == latest->sequence &&
           job.tick == latest->tick);
    assert(job.revision == before->revision && job.neutral == before->neutral &&
           job.plane == before->plane && job.ring_length == before->ring_length);
}

static void rebind_refusals(void)
{
    const struct FM_LiveJob job = {100, 7, 30, 2, 5, 3, 4, 4};
    /* The newest frame one to five frames ahead binds. */
    for (unsigned int age = 1; age <= FM_LIVE_MAX_RING; ++age) {
        struct FM_LiveJob latest = {200 + age, 7 + age, 30 + age, 0, 0, FM_LIVE_NO_PLANE, 4, 4};
        rebind_job(&job, &latest);
    }
    /* Nothing moves when the refusal holds. */
    const struct FM_LiveJob refusals[] = {
        {200, 8, 31, 0, 0, FM_LIVE_NO_PLANE, 3, 3},   /* another ring length */
        {200, 8, 31, 0, 0, FM_LIVE_NO_PLANE, 0, 0},   /* ring not measured */
        {100, 7, 30, 0, 0, FM_LIVE_NO_PLANE, 4, 4},   /* the job's own frame */
        {90, 6, 29, 0, 0, FM_LIVE_NO_PLANE, 4, 4},    /* older than the job */
        {200, 7 + FM_LIVE_MAX_RING + 1, 40, 0, 0, FM_LIVE_NO_PLANE, 4, 4},
    };
    for (unsigned int i = 0; i < sizeof refusals / sizeof refusals[0]; ++i) {
        struct FM_LiveJob copy = job;
        assert(!FM_LiveSchedule_rebind(&copy, &refusals[i]));
        assert(copy.source == job.source && copy.sequence == job.sequence &&
               copy.tick == job.tick && copy.revision == job.revision &&
               copy.neutral == job.neutral && copy.plane == job.plane &&
               copy.ring_length == job.ring_length);
    }
    /* Age wraps with unsigned subtraction. */
    struct FM_LiveJob wrapped = {1, UINT_MAX, 1, 0, 0, FM_LIVE_NO_PLANE, 4, 4};
    struct FM_LiveJob newer = {2, 2, 3, 0, 0, FM_LIVE_NO_PLANE, 4, 4};
    rebind_job(&wrapped, &newer);
}

/* A worker that is always behind: each job takes longer than a frame and the
 * next one is queued when it ends. Time runs in 0.1 ms steps. */
struct paced_result {
    unsigned int shown, abandoned, dropped;
};

static struct paced_result paced_cadence(unsigned int period, unsigned int duration, int pace)
{
    enum { FRAMES = 400, STEPS_PER_TICK = 100, CHECK_STEPS = 10 };
    struct FM_LiveSchedule s;
    FM_LiveSchedule_init(&s, FM_LIVE_MAX_PLANES);
    struct burst_slot slots[BURST_SLOTS] = {{.state = SLOT_IDLE}, {.state = SLOT_IDLE}};
    struct FM_LiveJob latest = {.plane = FM_LIVE_NO_PLANE};
    struct paced_result result = {0};
    unsigned int started = 0;
    int working = -1, queued = 0;
    for (unsigned int time = 0; time < FRAMES * period; ++time) {
        unsigned int tick = time / STEPS_PER_TICK;
        if (time % period == 0) {
            int ready = -1, idle = -1;
            s.occupied = 0;
            for (int slot = 0; slot < BURST_SLOTS; ++slot)
                if (slots[slot].state == SLOT_READY && (ready < 0 ||
                    (int)(slots[slot].frame.sequence - slots[ready].frame.sequence) < 0)) ready = slot;
            for (int slot = 0; slot < BURST_SLOTS; ++slot) {
                if (slots[slot].state == SLOT_IDLE) idle = slot;
                else if (slot != ready) s.occupied |= 1u << slots[slot].frame.plane;
            }
            struct FM_LiveStep out = FM_LiveSchedule_step(&s, 1 + time / period % 4, tick, 1, 0, 0, 0,
                ready >= 0 ? &slots[ready].frame : 0, idle >= 0, FM_LIVE_RESTORE_NONE);
            result.shown += out.fresh;
            if (out.complete)
                latest = (struct FM_LiveJob){
                    out.complete, s.sequence, tick, 0, 0, FM_LIVE_NO_PLANE, s.ring_length,
                    (unsigned char)FM_LiveSchedule_copyRing(&s),
                };
            if (ready >= 0 && out.result != FM_LIVE_RESULT_DEFERRED) slots[ready].state = SLOT_IDLE;
            if (out.job.plane != FM_LIVE_NO_PLANE) {
                int target = idle >= 0 ? idle : ready;
                assert(target >= 0 && slots[target].state == SLOT_IDLE);
                slots[target].frame = out.job;
                slots[target].state = SLOT_POSTED;
            }
        }
        if (working >= 0) {
            if (time - started >= duration) {
                slots[working].state = SLOT_READY;
                working = -1;
            } else if ((time - started) % CHECK_STEPS == 0 &&
                       !FM_LiveSchedule_canCopy(&slots[working].frame, s.sequence, tick)) {
                slots[working].state = SLOT_IDLE;
                working = -1;
                ++result.abandoned;
            }
        }
        while (working < 0) {
            int next = oldest_posted(slots);
            if (next < 0) {
                queued = 0;
                break;
            }
            (void)FM_LiveSchedule_rebind(&slots[next].frame, &latest);
            if (pace && queued && FM_LiveSchedule_startsLate(&slots[next].frame, tick, duration > 260)) {
                slots[next].state = SLOT_IDLE;
                ++result.dropped;
                continue;
            }
            queued = 1;
            slots[next].state = SLOT_WORKING;
            working = next;
            started = time;
        }
    }
    return result;
}

static void late_starts(void)
{
    const struct FM_LiveJob job = {100, 7, 30, 2, 5, 3, 4, 4};
    assert(!FM_LiveSchedule_startsLate(&job, 30, 1) && FM_LiveSchedule_startsLate(&job, 31, 1));
    assert(!FM_LiveSchedule_startsLate(&job, 31, 0) && FM_LiveSchedule_startsLate(&job, 32, 0));
    const struct FM_LiveJob three = {100, 7, 30, 2, 5, 3, 3, 3};
    assert(!FM_LiveSchedule_startsLate(&three, 40, 1));
    const struct FM_LiveJob wrapped = {100, 7, UINT_MAX, 2, 5, 3, 4, 4};
    assert(FM_LiveSchedule_startsLate(&wrapped, 0, 1) && !FM_LiveSchedule_startsLate(&wrapped, 0, 0));

    const unsigned int periods[] = {183, 200}, durations[] = {110, 170, 210, 240, 270, 300};
    for (unsigned int p = 0; p < 2; ++p)
        for (unsigned int d = 0; d < sizeof durations / sizeof durations[0]; ++d) {
            struct paced_result plain = paced_cadence(periods[p], durations[d], 0);
            struct paced_result paced = paced_cadence(periods[p], durations[d], 1);
            printf("late-starts period %.1f ms job %.0f ms: shown %u -> %u of 400, abandoned %u -> %u,"
                   " dropped %u\n", periods[p] / 10.0, durations[d] / 10.0, plain.shown, paced.shown,
                   plain.abandoned, paced.abandoned, paced.dropped);
            /* A job shorter than a frame is never late. */
            if (durations[d] < 180) assert(!paced.dropped && paced.shown == plain.shown);
            assert(paced.abandoned <= plain.abandoned);
        }
    fflush(stdout);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    switch (atoi(argv[1])) {
    case 0: cadence(5, 4, 183); break;
    case 1: cadence(3, 3, 540); break;
    case 2: repeated_hooks(); break;
    case 3: lifecycle(); break;
    case 4: neutral_hold(); break;
    case 5: rollover(); break;
    case 6: read_window(); break;
    case 7: restore_video(); break;
    case 8: reject_frames(1); break;
    case 9: reject_frames(3); break;
    case 10: reject_frames(4); break;
    case 11: late_completion(); break;
    case 12: shrink_lease(); break;
    case 13: delayed_cadence(); break;
    case 14: delayed_transitions(); break;
    case 15: late_binding(); break;
    case 16: rebind_refusals(); break;
    case 17: af_ring_growth(); break;
    case 18: late_starts(); break;
    case 19: cadence(5, 5, 183); break;
    case 20: cadence(5, 7, 183); break;
    case 21: long_rings(); break;
    default: return 1;
    }
    return 0;
}

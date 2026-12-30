/* The display owner's hold on stock's output switch under seeded
 * interleavings of stock's switch task (taking, re-taking and freeing the
 * hold), UILIB (stock's frame, which ends a hold to the next frame) and the
 * UI task (the owner, which ends a hold left unanswered for
 * FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS).
 *
 * Before display_hold.c the hold kept its kind and its start in two words.
 * A hold taken again while stock's frame freed a HELD_TO_FRAME hold saw the
 * old hold, kept the old start, and the owner ended the new hold at once as
 * OUTPUT_HOLD. */
#include "utest.h"
#include "fm_elapsed.h"
#include "fm_interleave.h"
#include "display_hold.h"

#include <stdio.h>
#include <string.h>

#define SEEDS 3000u
#define ACTIONS 600u
#define SKEW_MS 2u

enum violation { NONE, ENDED_EARLY };

/* What the seeds exercised, summed over a run. */
struct seen {
    unsigned int taken;  /* holds that began */
    unsigned int framed; /* holds stock's frame ended */
    unsigned int ended;  /* holds the owner ended, when due */
};

struct world;
struct model {
    const char *name;
    /* One action of stock's switch task, which holds as `next` (or frees). */
    void (*stock)(struct world *w);
    int (*frame)(struct world *w);
    /* One action of the owner: 1 when it ended the hold. */
    int (*follow)(struct world *w);
    enum FM_FocalDisplayHold (*kind)(struct world *w);
};

struct world {
    struct FM_Interleave clock;
    const struct model *model;
    /* Stock's switch task: what it holds as, and where it is in the call. */
    enum FM_FocalDisplayHold next;
    int stock_phase, follow_phase;
    unsigned int ticket, stock_now, follow_now;
    /* The current hold's two words, before display_hold.c. */
    volatile unsigned int old_hold, old_hold_ms;
    struct FM_FocalDisplayHoldWord hold;
    /* The true time the hold in force began. */
    uint32_t held_since;
    enum violation violation;
    char detail[160];
};

static uint32_t read_clock(struct world *w)
{
    return w->clock.clock - FM_Interleave_below(&w->clock, SKEW_MS + 1u);
}

static enum FM_FocalDisplayHold pick(struct world *w)
{
    static const enum FM_FocalDisplayHold kinds[] = {
        FM_FOCAL_DISPLAY_FREE, FM_FOCAL_DISPLAY_HELD, FM_FOCAL_DISPLAY_HELD_TO_FRAME, FM_FOCAL_DISPLAY_HELD_TO_FRAME,
    };
    return kinds[FM_Interleave_below(&w->clock, 4u)];
}

/* FM_FocalDisplay_hold before display_hold.c, a statement at a time:
 *   if (next != FREE && hold == FREE) hold_ms = now();
 *   hold = next; */
static void two_words_stock(struct world *w)
{
    if (w->stock_phase == 0) {
        w->next = pick(w);
        if (w->next != FM_FOCAL_DISPLAY_FREE && w->old_hold == FM_FOCAL_DISPLAY_FREE)
            w->old_hold_ms = read_clock(w);
        w->stock_phase = 1;
    } else {
        w->old_hold = w->next;
        w->stock_phase = 0;
    }
}

static int two_words_frame(struct world *w)
{
    return __sync_bool_compare_and_swap(&w->old_hold, FM_FOCAL_DISPLAY_HELD_TO_FRAME, FM_FOCAL_DISPLAY_FREE);
}

static int two_words_follow(struct world *w)
{
    /* FM_FocalDisplay__follow at 8db75f9f400: the deadline from hold_ms. */
    if (w->old_hold == FM_FOCAL_DISPLAY_FREE) return 0;
    if ((int)(read_clock(w) - (w->old_hold_ms + FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS)) < 0) return 0;
    w->old_hold = FM_FOCAL_DISPLAY_FREE;
    return 1;
}

static enum FM_FocalDisplayHold two_words_kind(struct world *w) { return (enum FM_FocalDisplayHold)w->old_hold; }

/* FM_FocalDisplay_hold now: take, read the clock, stamp. */
static void one_word_stock(struct world *w)
{
    switch (w->stock_phase) {
    case 0:
        w->next = pick(w);
        if (w->next == FM_FOCAL_DISPLAY_FREE) {
            FM_FocalDisplayHold_free(&w->hold);
            return;
        }
        w->ticket = FM_FocalDisplayHold_take(&w->hold, w->next);
        if (w->ticket) w->stock_phase = 1;
        return;
    case 1:
        w->stock_now = read_clock(w);
        w->stock_phase = 2;
        return;
    default:
        FM_FocalDisplayHold_stamp(&w->hold, w->ticket, w->stock_now);
        w->stock_phase = 0;
        return;
    }
}

static int one_word_frame(struct world *w) { return FM_FocalDisplayHold_stockFrame(&w->hold); }

/* FM_FocalDisplay__follow now: its clock read, then the hold's wait. */
static int one_word_follow(struct world *w)
{
    if (w->follow_phase == 0) {
        w->follow_now = read_clock(w);
        w->follow_phase = 1;
        return 0;
    }
    w->follow_phase = 0;
    if (FM_FocalDisplayHold_waited(&w->hold, w->follow_now) < FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS) return 0;
    FM_FocalDisplayHold_free(&w->hold);
    return 1;
}

static enum FM_FocalDisplayHold one_word_kind(struct world *w) { return FM_FocalDisplayHold_kind(&w->hold); }

static const struct model two_words = {
    "before display_hold.c (kind and start in two words)", two_words_stock, two_words_frame,
    two_words_follow, two_words_kind,
};
static const struct model one_word = {
    "current", one_word_stock, one_word_frame, one_word_follow, one_word_kind,
};

static enum violation run(const struct model *model, char *detail, size_t size,
                          struct seen *seen)
{
    uint32_t seed;
    memset(seen, 0, sizeof *seen);
    for (seed = 1; seed <= SEEDS; ++seed) {
        struct world w;
        unsigned int action;
        memset(&w, 0, sizeof w);
        w.model = model;
        FM_Interleave_init(&w.clock, seed, FM_Interleave_start(seed));
        for (action = 0; action < ACTIONS && !w.violation; ++action) {
            const enum FM_FocalDisplayHold before = model->kind(&w);
            uint32_t held;
            int ended = 0;
            (void)FM_Interleave_advance(&w.clock, FM_Interleave_chance(&w.clock, 50u) ? 1500u : 60u);
            switch (FM_Interleave_below(&w.clock, 3u)) {
            case 0: model->stock(&w); break;
            case 1: seen->framed += model->frame(&w) ? 1u : 0u; break;
            default: ended = model->follow(&w); break;
            }
            /* The owner ends only a hold in force for the whole wait. */
            held = FM_Elapsed_since(w.clock.clock, w.held_since);
            if (ended && held + 2u * SKEW_MS < FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS) {
                w.violation = ENDED_EARLY;
                snprintf(w.detail, sizeof w.detail, "%s: seed %u, clock %u: hold ended after %u ms",
                         model->name, seed, w.clock.clock, held);
            } else if (ended) {
                ++seen->ended;
            }
            if (before == FM_FOCAL_DISPLAY_FREE && model->kind(&w) != FM_FOCAL_DISPLAY_FREE) {
                w.held_since = w.clock.clock;
                ++seen->taken;
            }
        }
        if (w.violation) {
            snprintf(detail, size, "%s", w.detail);
            return w.violation;
        }
    }
    return NONE;
}

UTEST(display_hold_interleave, one_word_hold_ends_only_when_due)
{
    char detail[160] = "";
    struct seen seen;
    const enum violation found = run(&one_word, detail, sizeof detail, &seen);
    if (found) printf("%s\n", detail);
    ASSERT_EQ(NONE, found);
    printf("  holds taken %u, ended by stock's frame %u, ended by the owner %u\n", seen.taken,
           seen.framed, seen.ended);
    /* The rule was tried: holds began, stock's frame ended most, and the
     * owner ended some that were left unanswered (a hold that is never
     * ended is never ended early). */
    EXPECT_GT(seen.taken, SEEDS);
    EXPECT_GT(seen.framed, SEEDS);
    EXPECT_GT(seen.ended, 0u);
}

UTEST(display_hold_interleave, two_words_end_a_hold_taken_as_stock_frees_the_last)
{
    char detail[160] = "";
    struct seen seen;
    ASSERT_EQ(ENDED_EARLY, run(&two_words, detail, sizeof detail, &seen));
    printf("found: %s\n", detail);
}

UTEST_MAIN();

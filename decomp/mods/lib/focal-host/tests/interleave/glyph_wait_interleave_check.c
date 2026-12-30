/* The renderer's glyph wait under seeded interleavings of the UI task
 * (posting the glyph job), UILIB (running it, sometimes for seconds behind
 * stock's own work) and the frame build, which holds a frame with blank
 * glyphs, draws it late, or fails a job that never started.
 *
 * Stock's millisecond clock can read a little behind between tasks (kit
 * 152b: the job's stamp was newer than the renderer's later read), so each
 * read here is up to SKEW_MS behind the true clock.
 *
 * The emulator never reaches the hold:
 * UILIB finishes every job before the frame build. This check drives
 * FM_FocalGlyphWait_blank and FM_FocalGlyphWait_deadline, the renderer's whole
 * decision, through HOLD, LATE, DRAW and JOB_NOT_RUN. */
#include "utest.h"
#include "fm_elapsed.h"
#include "fm_interleave.h"
#include "glyph_wait.h"
#include "fm_post_deadline.h"
#include "historic/historic.h"

#include <stdio.h>
#include <string.h>

#define SEEDS 3000u
#define ACTIONS 800u
#define SKEW_MS 2u
/* UILIB is busy with stock's work for up to this long at a time. */
#define UILIB_BUSY_MS 1500u

/* The current renderer: the job's FM_PostDeadline, armed before the post and
 * stamped after it. */
static struct FM_PostDeadline current_deadline;
static struct FM_PostDeadline current_loaded;
static void current_reset(void)
{
    memset(&current_deadline, 0, sizeof current_deadline);
    memset(&current_loaded, 0, sizeof current_loaded);
}
static unsigned int current_arm(void) { return FM_PostDeadline_arm(&current_deadline); }
static void current_stamp(unsigned int ticket, unsigned int now)
{
    FM_PostDeadline_stamp(&current_deadline, ticket, now);
}
static void current_start(void) { FM_PostDeadline_clear(&current_deadline); }
static void current_load(void) { current_loaded.state = current_deadline.state; }
static int current_loaded_waiting(void) { return FM_PostDeadline_waiting(&current_loaded); }
static enum FM_FocalGlyphWaitAction current_decide(struct FM_FocalGlyphWait *wait, unsigned int now,
                                                 unsigned int revision, unsigned int opening,
                                                 unsigned int *left)
{
    const enum FM_FocalGlyphWaitAction action = FM_FocalGlyphWait_blank(
        wait, now, revision, opening, 0u, FM_PostDeadline_waited(&current_loaded, now));
    *left = FM_FocalGlyphWait_deadline(wait, now, FM_FocalGlyphWait_holding(wait, now),
                                     FM_PostDeadline_left(&current_loaded, now, FM_FOCAL_GLYPH_JOB_RUN_MS));
    return action;
}
static const struct Historic_GlyphPost current = {
    "current", current_reset, current_arm, current_stamp, 0, current_start, current_load,
    current_decide, current_loaded_waiting,
};

enum violation { NONE, JOB_FAILED_EARLY, LATE_EARLY, HELD_WITHOUT_WAKE, OVERSLEPT };
enum job { IDLE, ARMED, POSTED, RUNNING };

struct world {
    struct FM_Interleave clock;
    const struct Historic_GlyphPost *policy;
    /* The job's state and the true time of its post. */
    enum job job;
    /* The true time of the post. */
    uint32_t posted_true;
    unsigned int ticket;
    /* The poster has posted and still has to stamp. */
    int stamp_pending;
    /* The screen: its revision, and whether its glyphs are still missing. */
    unsigned int revision, opening, missing;
    struct FM_FocalGlyphWait wait;
    uint32_t wait_start_true;
    /* The frame build's loads and its clock read. */
    int build_phase;
    unsigned int build_now;
    uint32_t build_true;
    int failed;
    enum violation violation;
    char detail[160];
};

static unsigned int counts[4];

static uint32_t read_clock(struct world *w)
{
    return w->clock.clock - FM_Interleave_below(&w->clock, SKEW_MS + 1u);
}

static void violate(struct world *w, enum violation v, const char *what, uint32_t value)
{
    if (w->violation) return;
    w->violation = v;
    snprintf(w->detail, sizeof w->detail, "%s: seed %u, clock %u: %s %u", w->policy->name,
             w->clock.seed, w->clock.clock, what, value);
}

/* The UI task finds glyphs missing and posts the job (queue_glyph_job):
 * one action per step, so any other task can run between them. */
static void poster(struct world *w)
{
    if (w->stamp_pending) {
        /* UILIB may already have started the job, or finished it: the
         * stamp then lands on nothing. */
        w->policy->stamp(w->ticket, read_clock(w));
        w->stamp_pending = 0;
    } else if (w->job == IDLE && w->missing) {
        w->ticket = w->policy->arm();
        if (w->policy->stamp_before_post) w->policy->stamp(w->ticket, read_clock(w));
        w->job = ARMED;
    } else if (w->job == ARMED) {
        w->posted_true = w->clock.clock; /* FM_FocalHostProvider_postGlyphJob */
        w->job = POSTED;
        w->stamp_pending = !w->policy->stamp_before_post;
    }
}

/* UILIB: stock's own work, or the job; a rare stall outlives the job's
 * deadline, as a lost job would. */
static void uilib(struct world *w)
{
    if (w->job == POSTED) {
        if (FM_Interleave_chance(&w->clock, 2u)) {
            (void)FM_Interleave_advance(&w->clock, 2u * FM_FOCAL_GLYPH_JOB_RUN_MS);
            return;
        }
        if (FM_Interleave_chance(&w->clock, 400u)) {
            (void)FM_Interleave_advance(&w->clock, UILIB_BUSY_MS);
            return;
        }
        w->policy->start();
        w->job = RUNNING;
    } else if (w->job == RUNNING) {
        (void)FM_Interleave_advance(&w->clock, 40u);
        w->missing = 0u;
        w->job = IDLE;
    }
}

/* Input or stock: a new screen or content revision whose glyphs are not in
 * the atlas yet. */
static void navigate(struct world *w)
{
    if (!FM_Interleave_chance(&w->clock, 60u)) return;
    if (FM_Interleave_chance(&w->clock, 500u)) ++w->opening;
    else ++w->revision;
    w->missing = 1u;
}

/* The frame build: load the post, read the clock, decide. */
static void build(struct world *w)
{
    enum FM_FocalGlyphWaitAction action;
    unsigned int left, start_before, active_before;
    uint32_t hold_left;
    int loaded_waiting;
    switch (w->build_phase) {
    case 0:
        if (!w->missing) {
            w->wait.active = 0u;
            return;
        }
        w->policy->load();
        w->build_phase = 1;
        return;
    case 1:
        w->build_now = read_clock(w);
        w->build_true = w->clock.clock;
        w->build_phase = 2;
        return;
    }
    w->build_phase = 0;
    active_before = w->wait.active;
    start_before = w->wait.start_ms;
    action = w->policy->decide(&w->wait, w->build_now, w->revision, w->opening, &left);
    loaded_waiting = w->policy->loaded_waiting();
    if (!active_before || w->wait.start_ms != start_before) {
        w->wait_start_true = w->build_true;
    }
    ++counts[action];
    switch (action) {
    case FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN:
        /* The job must really have waited its run time (less the skew). */
        if (!loaded_waiting ||
            FM_Elapsed_since(w->clock.clock, w->posted_true) + 2u * SKEW_MS < FM_FOCAL_GLYPH_JOB_RUN_MS)
            violate(w, JOB_FAILED_EARLY, "job not run after (true ms)",
                    FM_Elapsed_since(w->clock.clock, w->posted_true));
        else
            w->failed = 1;
        return;
    case FM_FOCAL_GLYPH_WAIT_LATE:
        if (FM_Elapsed_since(w->clock.clock, w->wait_start_true) + 2u * SKEW_MS < FM_FOCAL_GLYPH_WAIT_MS)
            violate(w, LATE_EARLY, "late after (true ms)",
                    FM_Elapsed_since(w->clock.clock, w->wait_start_true));
        return;
    case FM_FOCAL_GLYPH_WAIT_DRAW:
        return;
    case FM_FOCAL_GLYPH_WAIT_HOLD:
        break;
    }
    /* A held frame wakes by the end of its wait, as of the build's clock
     * read, so the frame is drawn (late) on time; and never at once while
     * the wait is ahead (a busy loop). The job's wake can come later than
     * its true deadline when the build loaded an older post: a lost job is
     * then found that much later, never earlier (JOB_FAILED_EARLY). */
    hold_left = FM_Elapsed_left(w->build_true, w->wait_start_true, FM_FOCAL_GLYPH_WAIT_MS);
    if (!left) violate(w, HELD_WITHOUT_WAKE, "held with a deadline of", left);
    else if (left > hold_left + 2u * SKEW_MS) violate(w, OVERSLEPT, "held frame sleeps (ms)", left);
}

static enum violation run(const struct Historic_GlyphPost *policy, char *detail, size_t size)
{
    uint32_t seed;
    memset(counts, 0, sizeof counts);
    for (seed = 1; seed <= SEEDS; ++seed) {
        struct world w;
        unsigned int action;
        memset(&w, 0, sizeof w);
        w.policy = policy;
        policy->reset();
        w.missing = 1u;
        FM_Interleave_init(&w.clock, seed, FM_Interleave_start(seed));
        for (action = 0; action < ACTIONS && !w.violation && !w.failed; ++action) {
            (void)FM_Interleave_advance(&w.clock, 30u);
            switch (FM_Interleave_below(&w.clock, 4u)) {
            case 0: poster(&w); break;
            case 1: uilib(&w); break;
            case 2: navigate(&w); break;
            default: build(&w); break;
            }
        }
        if (w.violation) {
            snprintf(detail, size, "%s", w.detail);
            return w.violation;
        }
    }
    return NONE;
}

UTEST(glyph_wait_interleave, current_policy_holds_and_reaches_every_branch)
{
    char detail[160] = "";
    const enum violation found = run(&current, detail, sizeof detail);
    if (found) printf("%s\n", detail);
    ASSERT_EQ(NONE, found);
    printf("hold %u, late %u, draw %u, job not run %u\n", counts[FM_FOCAL_GLYPH_WAIT_HOLD],
           counts[FM_FOCAL_GLYPH_WAIT_LATE], counts[FM_FOCAL_GLYPH_WAIT_DRAW],
           counts[FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN]);
    ASSERT_GT(counts[FM_FOCAL_GLYPH_WAIT_HOLD], 0u);
    ASSERT_GT(counts[FM_FOCAL_GLYPH_WAIT_LATE], 0u);
    ASSERT_GT(counts[FM_FOCAL_GLYPH_WAIT_DRAW], 0u);
    ASSERT_GT(counts[FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN], 0u);
}

/* Kit 152b. */
UTEST(glyph_wait_interleave, a_raw_job_wait_fails_a_job_just_posted)
{
    char detail[160] = "";
    ASSERT_EQ(JOB_FAILED_EARLY, run(&historic_glyph_post_unsigned, detail, sizeof detail));
    printf("found: %s\n", detail);
}

/* Found by this check: a poster preempted between its clock read and the
 * post started the job's deadline early. */
UTEST(glyph_wait_interleave, a_stamp_read_before_the_post_fails_the_job_early)
{
    char detail[160] = "";
    ASSERT_EQ(JOB_FAILED_EARLY, run(&historic_glyph_post_stamped_before, detail, sizeof detail));
    printf("found: %s\n", detail);
}

UTEST_MAIN();

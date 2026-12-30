/* The frame step's post under seeded interleavings of the tasks that call
 * FM_FocalHost_schedule (input, the timer task's wakes) and the UI task
 * that runs posted steps behind camera layouts of up to 700 ms.
 *
 * Kit 151: copies of a step a slow layout only delayed piled up in the UI
 * queue, and Q drew 56 frames back to back. Kit 152: a task read the clock,
 * another posted the step, and the first measured -1 ms as 65.5 s and
 * latched STEP_NOT_RUN. The current policy must show neither, from any
 * seed; each earlier policy must show its bug. */
#include "utest.h"
#include "fm_elapsed.h"
#include "fm_interleave.h"
#include "step_post.h"
#include "historic/historic.h"

#include <stdio.h>
#include <string.h>

#define SEEDS 3000u
#define ACTIONS 600u
#define QUEUE 16u
#define LAYOUT_MS 700u
/* One UI queue post in this many is lost, as the camera's queue can. */
#define LOST_POST_PER_MILLE 3u

/* The current policy, behind the historic policies' interface. */
static struct FM_FocalStepPost current_post;
static void current_reset(void) { memset(&current_post, 0, sizeof current_post); }
static int current_overdue(unsigned int now, unsigned int *waited)
{
    return FM_FocalStepPost_overdue(&current_post, now, waited);
}
static unsigned int current_request(unsigned int now, unsigned int *lost_ms)
{
    (void)now; /* the current policy stamps after the post */
    *lost_ms = 0u;
    return FM_FocalStepPost_request(&current_post);
}
static void current_posted(unsigned int ticket, unsigned int now)
{
    FM_FocalStepPost_posted(&current_post, ticket, now);
}
static void current_unposted(void) { FM_FocalStepPost_unposted(&current_post); }
static int current_start(void) { FM_FocalStepPost_start(&current_post); return 1; }
static void current_finish(void) { FM_FocalStepPost_finish(&current_post); }
static const struct Historic_StepPost current = {
    "current", current_reset, current_overdue, current_request, current_posted, current_unposted,
    current_start, current_finish, 0,
};

enum violation { NONE, COPIES_QUEUED, OVERDUE_EARLY };

/* What the seeds exercised, summed over a run: a policy "holds" only if the
 * events its rules are about happened. */
struct seen {
    unsigned int posts;   /* steps the UI queue took */
    unsigned int lost;    /* posts the queue lost */
    unsigned int steps;   /* posted steps the UI task ran */
    unsigned int stamps;  /* posts stamped with a later clock read */
    unsigned int overdue; /* overdue reports that were true */
};

struct world {
    struct FM_Interleave clock;
    const struct Historic_StepPost *policy;
    /* Posted steps the UI task has not taken, and when each was posted. */
    uint32_t queue_ms[QUEUE];
    unsigned int queued;
    /* A post the queue lost: the step it carried never runs. */
    int lost;
    uint32_t lost_ms;
    int pending, failed;
    enum violation violation;
    char detail[160];
    struct seen *seen;
};

/* A task's program: read the clock, then use the value it read; after a
 * post, read the clock again and stamp the post with it. */
struct requester { int phase; uint32_t now, ticket; };

static void violate(struct world *w, enum violation v, const char *what, uint32_t value)
{
    if (w->violation) return;
    w->violation = v;
    snprintf(w->detail, sizeof w->detail, "%s: seed %u, clock %u: %s %u", w->policy->name,
             w->clock.seed, w->clock.clock, what, value);
}

/* The longest any posted step that has not started has really waited. */
static uint32_t longest_unstarted(const struct world *w)
{
    uint32_t longest = 0u;
    unsigned int i;
    for (i = 0; i < w->queued; ++i)
        if (FM_Elapsed_since(w->clock.clock, w->queue_ms[i]) > longest)
            longest = FM_Elapsed_since(w->clock.clock, w->queue_ms[i]);
    if (w->lost && FM_Elapsed_since(w->clock.clock, w->lost_ms) > longest)
        longest = FM_Elapsed_since(w->clock.clock, w->lost_ms);
    return longest;
}

static void check_overdue(struct world *w, uint32_t now)
{
    unsigned int waited = 0u;
    if (!w->policy->overdue || !w->policy->overdue(now, &waited)) return;
    /* An overdue step must really have waited the run time, and no longer
     * than it says (`now` can be older than the clock, never newer). */
    if (longest_unstarted(w) < FM_FOCAL_STEP_RUN_MS || waited > longest_unstarted(w))
        violate(w, OVERDUE_EARLY, "overdue, waited", waited);
    else {
        w->failed = 1; /* a lost step: the runtime fails, as on the camera */
        ++w->seen->overdue;
    }
}

/* 1 when the UI queue took the post (it can lose it afterwards). */
static int post(struct world *w)
{
    if (FM_Interleave_chance(&w->clock, LOST_POST_PER_MILLE)) {
        w->lost = 1;
        w->lost_ms = w->clock.clock;
        ++w->seen->lost;
        return 1;
    }
    if (w->queued == QUEUE) { w->policy->unposted(); return 0; }
    w->queue_ms[w->queued++] = w->clock.clock;
    ++w->seen->posts;
    if (w->queued > 1u) violate(w, COPIES_QUEUED, "step posts queued", w->queued);
    return 1;
}

/* FM_FocalHost_schedule, one action at a time. */
static void schedule(struct world *w, struct requester *r)
{
    unsigned int lost_ms;
    switch (r->phase) {
    case 0:
        r->now = w->clock.clock;
        r->phase = 1;
        return;
    case 1:
        if (!w->policy->overdue_after_request) check_overdue(w, r->now);
        w->pending = 1;
        r->ticket = w->policy->request(r->now, &lost_ms);
        r->phase = 0;
        if (r->ticket) {
            if (post(w) && w->policy->posted) r->phase = 2;
        } else if (w->policy->overdue_after_request) {
            check_overdue(w, r->now);
        }
        return;
    case 2:
        r->now = w->clock.clock;
        r->phase = 3;
        return;
    case 3:
        w->policy->posted(r->ticket, r->now);
        ++w->seen->stamps;
        r->phase = 0;
        return;
    }
}

/* The UI task: stock's own work, or the next posted step and its layout. */
static void ui_task(struct world *w, struct requester *wake)
{
    unsigned int i;
    if (!w->queued || FM_Interleave_chance(&w->clock, 300u)) {
        (void)FM_Interleave_advance(&w->clock, LAYOUT_MS);
        return;
    }
    for (i = 1; i < w->queued; ++i) w->queue_ms[i - 1] = w->queue_ms[i];
    --w->queued;
    if (!w->policy->start()) return;
    ++w->seen->steps;
    w->pending = 0;
    (void)FM_Interleave_advance(&w->clock, LAYOUT_MS);
    w->policy->finish();
    /* Work requested during the step: the timer task schedules again. */
    if (w->pending && wake->phase == 0) schedule(w, wake);
}

static enum violation run(const struct Historic_StepPost *policy, char *detail, size_t size,
                          struct seen *seen)
{
    uint32_t seed;
    memset(seen, 0, sizeof *seen);
    for (seed = 1; seed <= SEEDS; ++seed) {
        struct world w;
        struct requester input = {0, 0, 0}, timer = {0, 0, 0};
        unsigned int action;
        memset(&w, 0, sizeof w);
        w.policy = policy;
        w.seen = seen;
        policy->reset();
        FM_Interleave_init(&w.clock, seed, FM_Interleave_start(seed));
        for (action = 0; action < ACTIONS && !w.violation && !w.failed; ++action) {
            (void)FM_Interleave_advance(&w.clock, 20u);
            switch (FM_Interleave_below(&w.clock, 3u)) {
            case 0: schedule(&w, &input); break;
            case 1: schedule(&w, &timer); break;
            default: ui_task(&w, &timer); break;
            }
        }
        if (w.violation) {
            snprintf(detail, size, "%s", w.detail);
            return w.violation;
        }
    }
    return NONE;
}

UTEST(step_post_interleave, current_policy_holds_from_every_seed)
{
    char detail[160] = "";
    struct seen seen;
    const enum violation found = run(&current, detail, sizeof detail, &seen);
    if (found) printf("%s\n", detail);
    ASSERT_EQ(NONE, found);
    printf("  posts %u, lost %u, steps %u, stamps %u, overdue %u\n", seen.posts, seen.lost,
           seen.steps, seen.stamps, seen.overdue);
    /* The rules were tried: steps were posted, stamped and run, and lost
     * posts were reported overdue (a policy that never reports one cannot
     * report it early). A seed ends at its first true report, so there are
     * no more of them than lost posts. */
    EXPECT_GT(seen.posts, SEEDS);
    EXPECT_GT(seen.steps, SEEDS);
    EXPECT_GT(seen.stamps, SEEDS);
    EXPECT_GT(seen.lost, 0u);
    EXPECT_GT(seen.overdue, 0u);
    EXPECT_LE(seen.overdue, seen.lost);
}

/* Kit 151. */
UTEST(step_post_interleave, reposting_after_500_ms_queues_copies)
{
    char detail[160] = "";
    struct seen seen;
    ASSERT_EQ(COPIES_QUEUED, run(&historic_step_post_reposting, detail, sizeof detail, &seen));
    printf("found: %s\n", detail);
}

/* Kit 152. */
UTEST(step_post_interleave, a_raw_wait_from_an_older_clock_read_is_overdue)
{
    char detail[160] = "";
    struct seen seen;
    ASSERT_EQ(OVERDUE_EARLY, run(&historic_step_post_separate_words, detail, sizeof detail, &seen));
    printf("found: %s\n", detail);
}

/* Found by this check: a requester preempted between its clock read and its
 * post started the deadline early. */
UTEST(step_post_interleave, a_stamp_read_before_the_post_starts_the_deadline_early)
{
    char detail[160] = "";
    struct seen seen;
    ASSERT_EQ(OVERDUE_EARLY, run(&historic_step_post_stamped_at_request, detail, sizeof detail, &seen));
    printf("found: %s\n", detail);
}

UTEST_MAIN();

/* The X-Processor 4 glyph job (xp4/glyph_post.c, xp4/font-marks/font_use.c) under seeded interleavings of the two tasks on
 * core 0: `ui`, which asks for glyphs and runs the job, and stock's `uilib`, which draws the camera's own text.
 *
 * - Stock's font engine has one workspace, filled and read inside one call. The job must never start while `uilib` is
 *   inside one. Without the marks around stock's calls the check must find the overlap that stopped the X-S10 (emulator,
 *   2026-12-27). A language call sleeps inside, while it reads another font file.
 * - A posted job runs once, and it does run: when stock was in the engine, when the app's turn for stock's tasks slept
 *   in the middle, when the queue was full, when the marks came late, and when one was left over.
 * - A MENU press right after power-on asks for glyphs before stock has set its font up. A job that runs then gets every
 *   letter refused, and the menu stays without them: it must wait for the font, and run once it is there.
 *
 * `ui` runs before `uilib`: it takes the core at every point where an interrupt could, and gives it back only when it is
 * done or sleeps. */
#include "utest.h"
#include "fm_interleave.h"
#include "../../xp4/include/target/fm_focal_host_glyph_post.h"
#include "../../xp4/font-marks/font_use.h"
#include "../../include/target/fm_focal_host_provider.h"
#include "x70_menu.h"

#include <string.h>

#define SEEDS 3000u
#define ACTIONS 600u
/* A stock call is this many pieces long; `ui` can take the core between any two. */
#define CALL_PIECES 4

struct rules {
    int marked;             /* stock's calls carry the marks */
    int late;               /* ... which are in place only some time after the start, and are gone once more later */
    int font_late;          /* stock sets its font up only some time after the start */
    int left_over;          /* now and then a way out is missed */
    int languages;          /* now and then the call is a new language with another font file */
    int refuse;             /* the UI task's queue can be full */
    int polls;              /* the UI task asks for a waiting job between its other work */
};

static struct {
    struct FM_Interleave clock;
    struct rules rules;
    int placed;                         /* the marks are in stock's code */
    int font;                           /* stock has set its font up */
    int in_ui, in_uilib;                /* on the core, or preempted in the middle of a piece */
    unsigned int message;               /* counts stock's messages; one draws several texts */
    unsigned int calls;                 /* stock calls left of this message */
    int left;                           /* pieces left of the stock call `uilib` is in */
    int loads;                          /* that call reads a font file: it sleeps between its pieces */
    unsigned int thread[FM_FOCAL_THREADX_STATE_WORD + 1];  /* `uilib`'s ThreadX record: awake (0), or asleep */
    int entered;                        /* that call passed its mark on the way in */
    int posted;                         /* the renderer: from the post to the end of the job's last run */
    int quiet;                          /* nothing asks for glyphs any more, no queue is full */
    unsigned int ui_events;
    unsigned int turned_in;             /* the message during which the waiting job was last turned away */
    unsigned int runs, turned_away, came_back, same_message, overlaps, unposted, unmarked_runs, despite_mark;
    unsigned int asked_early, fontless_runs;
    unsigned int turned_away_loading;   /* ... while the call that reads a font file slept */
} w;
static void (*ui_callback)(void);

static void ui(void);

/* An interrupt: `ui` takes the core from `uilib`. */
static void preempt(void)
{
    if (!w.in_ui && FM_Interleave_chance(&w.clock, 350u)) ui();
}

int x70_menu_post(void (*callback)(void))
{
    preempt();
    if (w.rules.refuse && !w.quiet && FM_Interleave_chance(&w.clock, 250u)) return -16;
    ui_callback = callback;
    ++w.ui_events;
    preempt();
    return 0;
}

int FM_FocalHostXp4_fontMarked(void) { return !w.rules.marked || w.placed; }
int FM_FocalHost_fontReady(void) { return w.font && FM_FocalHostXp4_fontMarked(); }
unsigned int FM_FocalHost_timestampMs(void) { return w.clock.clock; }

static void asleep(int yes) { w.thread[FM_FOCAL_THREADX_STATE_WORD] = yes ? 3u : 0u; }

/* `uilib` gets the core: one piece of a stock call, or the next message. It sleeps between two messages, and between
 * two calls when it waits for the display. */
static void uilib(void)
{
    if (w.in_uilib) return;             /* the rest of a piece that lost the core runs when `ui` returns */
    w.in_uilib = 1;
    if (!w.left && w.calls) {
        if (FM_Interleave_chance(&w.clock, 300u)) {
            asleep(1);
        } else {
            asleep(0);
            --w.calls;
            w.entered = w.rules.marked;
            w.loads = w.rules.languages && FM_Interleave_chance(&w.clock, 150u);
            if (w.entered) FM_FocalHostXp4_fontEnters(w.thread, w.loads);
            w.left = CALL_PIECES;
        }
    } else if (!w.left) {
        ++w.message;
        asleep(1);
        if (w.placed && w.font && !w.quiet) w.calls = FM_Interleave_below(&w.clock, 8u);
    } else {
        --w.left;
        asleep(w.loads && w.left);
        /* The language call's way out is never missed: nothing else could say that its read is over. */
        if (!w.left && w.entered && (w.loads || !w.rules.left_over || !FM_Interleave_chance(&w.clock, 50u)))
            FM_FocalHostXp4_fontLeaves(w.loads);
    }
    w.in_uilib = 0;
}

/* The app's turn for stock's tasks: `ui` sleeps, and `uilib` goes on from where it was. */
static void between_work(void)
{
    unsigned int turns = FM_Interleave_below(&w.clock, 4u);
    while (turns--) {
        (void)FM_Interleave_advance(&w.clock, 10u);
        uilib();
    }
}
static const struct FM_FocalPage page = {.between_work = between_work};
struct FM_FocalHostScene FM_FocalHost__scene = {.page = &page};

static void job(void)
{
    if (w.left) ++w.overlaps;
    if (!w.posted) ++w.unposted;
    if (w.rules.marked && !w.placed) ++w.unmarked_runs;
    if (!w.font) ++w.fontless_runs;
    if (FM_FocalHostXp4_fontCalls) ++w.despite_mark;
    ++w.runs;
    if (w.turned_in) ++w.came_back;
    if (w.turned_in && w.turned_in == w.message) ++w.same_message;
    w.turned_in = 0;
    w.posted = 0;
    if (FM_Interleave_chance(&w.clock, 300u)) {     /* a run that reached its limit asks for the next one */
        w.posted = 1;
        FM_FocalHostXp4_glyphPost(job);
    }
}

static void ui(void)
{
    w.in_ui = 1;
    if (w.ui_events) {
        const unsigned int runs = w.runs;
        --w.ui_events;
        ui_callback();
        if (w.posted && runs == w.runs) {
            ++w.turned_away;
            if (w.left && w.thread[FM_FOCAL_THREADX_STATE_WORD]) ++w.turned_away_loading;
            w.turned_in = w.message;
        }
    }
    if (w.rules.polls) FM_FocalHostXp4_glyphPostWaiting();
    if (!w.quiet && !w.posted && FM_Interleave_chance(&w.clock, 500u)) {
        w.posted = 1;
        if (!w.font) ++w.asked_early;
        FM_FocalHostXp4_glyphPost(job);
    }
    w.in_ui = 0;
}

static void step(void)
{
    (void)FM_Interleave_advance(&w.clock, 5u);
    if (w.ui_events || FM_Interleave_chance(&w.clock, 400u)) ui(); else uilib();
}

struct result {
    unsigned int runs, turned_away, turned_away_loading, came_back, same_message, overlaps, unposted, unmarked_runs,
        despite_mark, asked_early, fontless_runs, lost;
};

static struct result run(struct rules rules)
{
    struct result sum = {0};
    unsigned int seed, i;
    for (seed = 1; seed <= SEEDS; ++seed) {
        memset(&w, 0, sizeof w);
        FM_Interleave_init(&w.clock, seed, FM_Interleave_start(seed));
        w.rules = rules;
        w.placed = !rules.late;
        w.font = !rules.font_late;
        for (i = 0; i < ACTIONS; ++i) {
            if (i == ACTIONS / 4u) w.placed = 1;
            if (rules.late && i == ACTIONS / 2u) w.placed = 0;     /* stock's code loaded again, before the marks */
            if (rules.late && i == ACTIONS * 2u / 3u) w.placed = 1;
            if (i == ACTIONS / 3u) w.font = 1;
            step();
        }
        /* Stock's last call ends, nothing new is asked for: the job must come by itself. */
        w.quiet = 1;
        for (i = 0; i < ACTIONS && (w.posted || w.left || w.calls || w.ui_events); ++i) step();
        sum.lost += w.posted != 0;
        sum.runs += w.runs;
        sum.turned_away += w.turned_away;
        sum.turned_away_loading += w.turned_away_loading;
        sum.came_back += w.came_back;
        sum.same_message += w.same_message;
        sum.overlaps += w.overlaps;
        sum.unposted += w.unposted;
        sum.unmarked_runs += w.unmarked_runs;
        sum.despite_mark += w.despite_mark;
        sum.asked_early += w.asked_early;
        sum.fontless_runs += w.fontless_runs;
        __sync_lock_test_and_set(&FM_FocalHostXp4_fontCalls, 0);
    }
    return sum;
}

#define SOUND(r) \
    EXPECT_EQ((r).overlaps, 0u); \
    EXPECT_EQ((r).unposted, 0u); \
    EXPECT_EQ((r).lost, 0u); \
    EXPECT_EQ((r).unmarked_runs, 0u); \
    EXPECT_EQ((r).fontless_runs, 0u); \
    EXPECT_GT((r).runs, SEEDS); \
    EXPECT_GT((r).turned_away, SEEDS)

/* Stock's way out brings the job back, before stock is done with its message. */
UTEST(glyph_post, starts_only_outside_stocks_calls)
{
    const struct result r = run((struct rules){.marked = 1});
    SOUND(r);
    EXPECT_EQ(r.despite_mark, 0u);
    EXPECT_GT(r.same_message, r.came_back * 3u / 4u);
}

UTEST(glyph_post, survives_full_queues)
{
    const struct result r = run((struct rules){.marked = 1, .refuse = 1, .polls = 1});
    SOUND(r);
}

UTEST(glyph_post, waits_for_the_marks)
{
    const struct result r = run((struct rules){.marked = 1, .late = 1, .polls = 1});
    SOUND(r);
}

/* MENU right after power-on. The way out of stock's first call brings the job, without a pass of the runtime's. */
UTEST(glyph_post, waits_for_the_font)
{
    const struct result r = run((struct rules){.marked = 1, .font_late = 1});
    SOUND(r);
    EXPECT_EQ(r.asked_early, SEEDS);
}

/* The same on a body without marks: there the runtime's passes bring it. */
UTEST(glyph_post, waits_for_the_font_without_marks)
{
    const struct result r = run((struct rules){.font_late = 1, .refuse = 1, .polls = 1});
    EXPECT_EQ(r.fontless_runs, 0u);
    EXPECT_EQ(r.lost, 0u);
    EXPECT_EQ(r.unposted, 0u);
    EXPECT_GT(r.runs, SEEDS);
    EXPECT_EQ(r.asked_early, SEEDS);
}

UTEST(glyph_post, survives_a_mark_left_over)
{
    const struct result r = run((struct rules){.marked = 1, .left_over = 1, .refuse = 1, .polls = 1});
    SOUND(r);
    EXPECT_GT(r.despite_mark, SEEDS);
}

/* `uilib` sleeps in the middle of the call: its sleep does not free the engine, and a mark left over does not either. */
UTEST(glyph_post, stays_out_while_a_font_file_is_read)
{
    const struct result r = run((struct rules){.marked = 1, .languages = 1});
    SOUND(r);
    EXPECT_GT(r.turned_away_loading, SEEDS);
}

UTEST(glyph_post, stays_out_of_the_read_with_a_mark_left_over)
{
    const struct result r = run((struct rules){.marked = 1, .languages = 1, .left_over = 1, .refuse = 1, .polls = 1});
    SOUND(r);
    EXPECT_GT(r.turned_away_loading, SEEDS);
}

/* Before the marks: the camera stopped. */
UTEST(glyph_post, without_marks_the_tasks_meet)
{
    const struct result r = run((struct rules){.polls = 1});
    EXPECT_GT(r.overlaps, 0u);
    EXPECT_EQ(r.lost, 0u);
}

UTEST_MAIN()

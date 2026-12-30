/* The Focal host's contract (README.md) over the synthetic camera of host/:
 * what attaches and why it is refused, one page open at a time, who owns a
 * held key, overlays, failures and the end. Each case runs in a process of its
 * own, since a camera's host starts once. */
#include "fm_focal_host.h"
#include "fm_focal_host_fixture.h"
#include "fm_focal_host_frame.h"
#include "focal_assets.h"
#include "focal_ui.h"
#include "step_post.h"
#include "utest.h"

#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#define F FM_FocalFixture
#define PRESS 0u
#define REPEAT 1u
#define RELEASE 0x80u

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        fflush(stderr); \
        _exit(1); \
    } \
} while (0)

static int in_own_process(void (*run)(void))
{
    int status = -1;
    const pid_t child = fork();
    if (!child) {
        run();
        _exit(0);
    }
    if (child < 0 || waitpid(child, &status, 0) != child) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#define CONTRACT(name) \
    static void name(void); \
    UTEST(focal_host_contract, name) { ASSERT_EQ(0, in_own_process(name)); } \
    static void name(void)

/* ---- Two pages ------------------------------------------------------------- */

/* A page opens at its key and closes at key 9, or when the check says so. */
struct page {
    unsigned int open_key, last_key, last_phase, keys, taken_keys, drawn, stops_left;
    int open, wants, failed, lost;
};
static struct page a = {.open_key = 1}, b = {.open_key = 2};

static int page_key(struct page *page, unsigned int key, unsigned int phase, int taken)
{
    ++page->keys;
    page->taken_keys += taken != 0;
    page->last_key = key;
    page->last_phase = phase;
    if (taken || phase == RELEASE) return taken;
    if (page->open && key == 9u) { page->open = 0; return 1; }
    if (page->open) return key != 8u; /* key 8 stays stock's */
    if (key != page->open_key) return 0;
    page->open = 1;
    return 1;
}
static unsigned int steps_wanted;
static enum FM_FocalStep page_step(struct page *page)
{
    if (steps_wanted) {
        --steps_wanted;
        FM_FocalHost_changed();
    }
    if (page->wants) { page->wants = 0; page->open = 1; }
    return page->open ? FM_FOCAL_LAYOUT : FM_FOCAL_IDLE;
}
static int page_stop(struct page *page)
{
    if (page->stops_left) { --page->stops_left; return 0; }
    page->open = 0;
    return 1;
}

static const struct Focal_Artwork artwork;
static int pressed(unsigned int phase) { return phase == PRESS; }
static int released(unsigned int phase) { return phase == RELEASE; }
static int has_release(unsigned int key) { return key < 100u; }

#define PAGE(name) \
    static void name##_root(const void *props) \
    { \
        (void)props; \
        ++name.drawn; \
        CLAY(CLAY_ID("page"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {} \
    } \
    static int name##_key(unsigned int key, unsigned int phase, int taken) \
    { return page_key(&name, key, phase, taken); } \
    static enum FM_FocalStep name##_step(void) { return page_step(&name); } \
    static void name##_component(FM_FocalComponent *component, const void **props, unsigned int *opening) \
    { \
        *component = name.open ? name##_root : 0; \
        if (props) *props = 0; \
        if (opening) *opening = 1; \
    } \
    static int name##_stop(void) { return page_stop(&name); } \
    static void name##_failed(int error) { name.failed = error; name.open = 0; } \
    static void name##_lost(void) { ++name.lost; } \
    static const struct FM_FocalRoot name##_callbacks = { \
        .key = name##_key, .step = name##_step, .component = name##_component, \
        .stop = name##_stop, .failed = name##_failed, .context_lost = name##_lost, \
    }; \
    static const struct FM_FocalPage page_##name = { \
        .root = &name##_callbacks, .artwork = &artwork, .key_pressed = pressed, \
        .key_released = released, .key_has_release = has_release, \
    }
PAGE(a);
PAGE(b);

static void settle(void) { CHECK(FM_FocalFixture_run(1000) < 1000); }
static int press(unsigned int key) { return FM_FocalFixture_key(key, PRESS); }
static int release(unsigned int key) { return FM_FocalFixture_key(key, RELEASE); }
static void tap(unsigned int key)
{
    CHECK(press(key));
    CHECK(release(key));
    settle();
}
static void both_attached(void)
{
    CHECK(FM_FocalHost_attachPage(&page_a) == 0);
    CHECK(FM_FocalHost_attachPage(&page_b) == 0);
    settle();
}

/* ---- Attaching --------------------------------------------------------------- */

CONTRACT(a_page_is_refused_with_its_reason)
{
    static struct FM_FocalPage more[FM_FOCAL_PAGES];
    static const struct FM_FocalFrames *const some_frames = (const void *)&artwork;
    static struct FM_FocalWarm warm;
    struct FM_FocalPage page;
    unsigned int i;
    CHECK(FM_FocalHost_attachPage(0) == FM_FOCAL_ERROR_INVALID_CONFIG);
    page = page_a; page.root = 0;
    CHECK(FM_FocalHost_attachPage(&page) == FM_FOCAL_ERROR_INVALID_CONFIG);
    page = page_a; page.artwork = 0;
    CHECK(FM_FocalHost_attachPage(&page) == FM_FOCAL_ERROR_INVALID_CONFIG);
    page = page_a; page.key_released = 0;
    CHECK(FM_FocalHost_attachPage(&page) == FM_FOCAL_ERROR_INVALID_CONFIG);
    page = page_a; page.frames = some_frames;
    CHECK(FM_FocalHost_attachPage(&page) == FM_FOCAL_ERROR_INVALID_CONFIG);
    F.refuse_storage = 1;
    CHECK(FM_FocalHost_attachPage(&page_a) == FM_FOCAL_ERROR_STACK_ALLOC);
    F.refuse_storage = 0;
    CHECK(FM_FocalHost_attachPage(&page_a) == 0);
    CHECK(FM_FocalHost_attachPage(&page_a) == FM_FOCAL_ERROR_ATTACHED);
    page = page_b; page.warm = &warm;
    CHECK(FM_FocalHost_attachPage(&page) == FM_FOCAL_ERROR_EXCLUSIVE);
    page = page_b; page.resident = 1;
    CHECK(FM_FocalHost_attachPage(&page) == FM_FOCAL_ERROR_EXCLUSIVE);
    for (i = 1; i < FM_FOCAL_PAGES; ++i) {
        more[i] = page_b;
        CHECK(FM_FocalHost_attachPage(&more[i]) == 0);
    }
    CHECK(FM_FocalHost_attachPage(&page_b) == FM_FOCAL_ERROR_FULL);
}

static int first_shown, second_shown, first_keys, second_keys, overlay_error;
static char declared[8];
static unsigned int declared_count;
static int show_first(void) { return first_shown; }
static int show_second(void) { return second_shown; }
static void declare(char name)
{
    if (declared_count < sizeof declared) declared[declared_count++] = name;
    CLAY(CLAY_ID_LOCAL("overlay"), {.layout = {.sizing = {CLAY_SIZING_FIXED(40), CLAY_SIZING_FIXED(20)}}}) {}
}
static void draw_first(void) { declare('1'); }
static void draw_second(void)
{
    declare('2');
    if (overlay_error) FM_FocalHost_fail(overlay_error);
}
static int first_key(unsigned int key, unsigned int phase, int taken)
{
    (void)phase;
    first_keys += taken || key == 5u || key == 6u;
    return taken || key == 5u || key == 6u;
}
static int second_key(unsigned int key, unsigned int phase, int taken)
{
    (void)phase;
    second_keys += taken || key == 5u;
    return taken || key == 5u;
}
static const struct FM_FocalOverlay first = {
    .shown = show_first, .component = draw_first, .key = first_key, .order = 1, .recordable = 1,
};
static const struct FM_FocalOverlay second = {
    .shown = show_second, .component = draw_second, .key = second_key, .order = 2,
};

CONTRACT(an_overlay_is_refused_with_its_reason)
{
    static struct FM_FocalOverlay more[FM_FOCAL_OVERLAYS];
    struct FM_FocalOverlay overlay = first;
    const unsigned int capabilities = F.capabilities;
    unsigned int i;
    overlay.component = 0;
    CHECK(FM_FocalHost_attachOverlay(&overlay) == FM_FOCAL_ERROR_INVALID_CONFIG);
    F.capabilities &= ~(1u << FM_FOCAL_CAPABILITY_OVERLAYS);
    CHECK(!FM_FocalHost_supports(FM_FOCAL_CAPABILITY_OVERLAYS));
    CHECK(FM_FocalHost_attachOverlay(&first) == FM_FOCAL_ERROR_UNSUPPORTED);
    F.capabilities = capabilities;
    CHECK(FM_FocalHost_supports(FM_FOCAL_CAPABILITY_OVERLAYS));
    CHECK(!FM_FocalHost_supports(FM_FOCAL_CAPABILITY_TOUCH));
    CHECK(FM_FocalHost_attachOverlay(&first) == 0);
    CHECK(FM_FocalHost_attachOverlay(&first) == FM_FOCAL_ERROR_ATTACHED);
    for (i = 1; i < FM_FOCAL_OVERLAYS; ++i) {
        more[i] = second;
        CHECK(FM_FocalHost_attachOverlay(&more[i]) == 0);
    }
    CHECK(FM_FocalHost_attachOverlay(&second) == FM_FOCAL_ERROR_FULL);
}

CONTRACT(a_resident_page_has_the_host_to_itself)
{
    static struct FM_FocalPage page;
    page = page_a;
    page.resident = 1;
    CHECK(FM_FocalHost_attachPage(&page) == 0);
    CHECK(FM_FocalHost_attachPage(&page_b) == FM_FOCAL_ERROR_EXCLUSIVE);
    CHECK(FM_FocalHost_attachOverlay(&first) == FM_FOCAL_ERROR_EXCLUSIVE);
}

CONTRACT(nothing_runs_before_anything_attached)
{
    CHECK(FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_CLOSED);
    CHECK(FM_FocalHost_displayHidden() && FM_FocalHost_displayReleased());
    CHECK(FM_FocalHost_givenToStock() && !FM_FocalHost_pageOpen());
    FM_FocalHost_changed();
    CHECK(FM_FocalFixture_run(1) == 0);
    CHECK(FM_FocalHost_stop() == 0);
    CHECK(FM_FocalHost_attachPage(&page_a) == FM_FOCAL_ERROR_STOPPING);
}

/* ---- Pages -------------------------------------------------------------------- */

CONTRACT(one_page_is_open_at_a_time)
{
    CHECK(FM_FocalHost_requestOpen(&page_b) == FM_FOCAL_ERROR_ATTACHED);
    both_attached();
    CHECK(!FM_FocalHost_pageOpen() && !F.shows);
    tap(1);
    CHECK(FM_FocalHost_pageIsOpen(&page_a) && !FM_FocalHost_pageIsOpen(&page_b));
    CHECK(F.shows && a.drawn && !FM_FocalHost_givenToStock());
    CHECK(FM_FocalHost_requestOpen(&page_b) == FM_FOCAL_ERROR_PAGE_OPEN);
    /* The other page's entry key is the open page's. */
    tap(2);
    CHECK(a.last_key == 2 && !b.open);
    /* A page that wants to open meanwhile waits for the open one. */
    b.wants = 1;
    FM_FocalHost_schedule();
    settle();
    CHECK(FM_FocalHost_pageIsOpen(&page_a) && !b.drawn);
    b.open = 0;
    tap(9);
    CHECK(!FM_FocalHost_pageOpen() && FM_FocalHost_givenToStock());
    CHECK(FM_FocalHost_released());
    CHECK(F.blocks == 1); /* only the host's stacks stay */
    b.wants = 1;
    CHECK(FM_FocalHost_requestOpen(&page_b) == 0);
    CHECK(FM_FocalHost_requestOpen(&page_a) == FM_FOCAL_ERROR_PAGE_OPEN);
    settle();
    CHECK(FM_FocalHost_pageIsOpen(&page_b) && b.drawn);
}

static int is_covered;
static int covered(void) { return is_covered; }

CONTRACT(a_covered_page_keeps_its_storage)
{
    static struct FM_FocalPage page;
    int blocks;
    page = page_a;
    page.covered = covered;
    CHECK(FM_FocalHost_attachPage(&page) == 0);
    tap(1);
    CHECK(!FM_FocalHost_givenToStock());
    blocks = F.blocks;
    is_covered = 1;
    FM_FocalHost_schedule();
    settle();
    CHECK(FM_FocalHost_givenToStock() && FM_FocalHost_pageIsOpen(&page));
    CHECK(F.blocks == blocks && !F.closes);
    is_covered = 0;
    FM_FocalHost_schedule();
    settle();
    CHECK(!FM_FocalHost_givenToStock());
}

/* ---- Keys --------------------------------------------------------------------- */

CONTRACT(a_taken_press_keeps_its_owner_after_the_page_closed)
{
    both_attached();
    tap(1);
    CHECK(press(9));
    settle();
    CHECK(!FM_FocalHost_pageOpen() && FM_FocalHost_keysHeld());
    CHECK(press(2)); /* the other page opens meanwhile */
    settle();
    CHECK(FM_FocalHost_pageIsOpen(&page_b));
    b.last_key = 0;
    CHECK(FM_FocalFixture_key(9, REPEAT));
    CHECK(a.last_key == 9 && a.last_phase == REPEAT);
    F.stock_released = 0;
    CHECK(release(9));
    CHECK(a.last_key == 9 && a.last_phase == RELEASE && a.taken_keys >= 2);
    CHECK(b.last_key != 9 && F.stock_released == 9);
    CHECK(release(2) && !FM_FocalHost_keysHeld());
}

CONTRACT(a_press_left_to_stock_stays_stocks)
{
    both_attached();
    CHECK(!press(8) && !release(8) && !FM_FocalHost_keysHeld());
    tap(1);
    CHECK(!press(8));
    CHECK(a.last_key == 8 && !FM_FocalHost_keysHeld());
    CHECK(!release(8));
}

CONTRACT(a_one_shot_code_waits_for_no_release)
{
    both_attached();
    tap(1);
    CHECK(press(0x2023));
    CHECK(a.last_key == 0x2023 && !FM_FocalHost_keysHeld());
    CHECK(press(0x2023) && !FM_FocalHost_keysHeld());
    CHECK(FM_FocalHost_inputDeclinedCount == 0);
}

CONTRACT(a_stock_key_can_be_injected)
{
    both_attached();
    CHECK(FM_FocalHost_injectKey(0x31) == 0 && F.injected == 0x31);
}

/* ---- Requests ------------------------------------------------------------------ */

CONTRACT(requests_coalesce_into_one_step)
{
    unsigned int steps, i;
    FM_FocalMark mark;
    both_attached();
    tap(1);
    steps = F.steps;
    for (i = 0; i < 10; ++i) FM_FocalHost_changed();
    mark = FM_FocalHost_requestedMark();
    CHECK(!FM_FocalHost_presentedSince(mark));
    CHECK(FM_FocalFixture_run(1) == 1 && F.steps == steps + 1);
    settle();
    CHECK(FM_FocalHost_layoutCurrent() && FM_FocalHost_presentedSince(mark));
    /* Nothing asks, so nothing runs. */
    CHECK(FM_FocalFixture_run(1) == 0);
    CHECK(FM_FocalHost_wakeAfter(250) == 0 && F.wake_armed && F.wake_ms == 250);
    F.capabilities &= ~(1u << FM_FOCAL_CAPABILITY_WAKE_AFTER);
    CHECK(FM_FocalHost_wakeAfter(250) < 0);
}

/* ---- Overlays ------------------------------------------------------------------- */

static void overlays_attached(void)
{
    /* The stack follows `order`, not who attached first. */
    CHECK(FM_FocalHost_attachOverlay(&second) == 0);
    CHECK(FM_FocalHost_attachOverlay(&first) == 0);
    first_shown = second_shown = 1;
    FM_FocalHost_changed();
    settle();
    CHECK(FM_FocalHost_overlayShown(&first) && FM_FocalHost_overlayShown(&second));
}

CONTRACT(overlays_stack_over_the_shooting_display)
{
    overlays_attached();
    CHECK(F.shows == 1 && declared_count >= 2 && declared[0] == '1' && declared[1] == '2');
    /* From the top down; one key each. */
    CHECK(press(5) && second_keys == 1 && first_keys == 0);
    CHECK(press(6) && first_keys == 1);
    CHECK(!press(7) && !release(7));
    /* A press outlives its overlay; a new one is stock's. */
    second_shown = 0;
    FM_FocalHost_changed();
    settle();
    CHECK(!FM_FocalHost_overlayShown(&second) && FM_FocalHost_overlayShown(&first));
    CHECK(release(5) && second_keys == 2 && release(6) && first_keys == 2);
    /* Only a recordable overlay is in a recorded picture, and none is over
     * stock's own screens. */
    second_shown = F.recorded = 1;
    FM_FocalHost_changed();
    settle();
    CHECK(FM_FocalHost_overlayShown(&first) && !FM_FocalHost_overlayShown(&second));
    F.recorded = F.shooting = 0;
    FM_FocalHost_changed();
    settle();
    CHECK(!FM_FocalHost_overlayShown(&first) && FM_FocalHost_givenToStock());
    CHECK(!press(5) && !release(5));
}

CONTRACT(a_page_opens_over_the_overlays)
{
    CHECK(FM_FocalHost_attachPage(&page_a) == 0);
    overlays_attached();
    tap(1);
    CHECK(FM_FocalHost_pageIsOpen(&page_a) && !FM_FocalHost_overlayShown(&first));
    tap(9);
    CHECK(!FM_FocalHost_pageOpen() && FM_FocalHost_overlayShown(&first));
}

CONTRACT(a_failed_overlay_is_dropped_alone)
{
    CHECK(FM_FocalHost_attachPage(&page_a) == 0);
    overlays_attached();
    overlay_error = -200;
    FM_FocalHost_changed();
    settle();
    CHECK(F.last_error == -200 && !a.failed);
    CHECK(!FM_FocalHost_failed());
    CHECK(FM_FocalHost_overlayShown(&first) && !FM_FocalHost_overlayShown(&second));
    /* Wanted anew, it gets another chance. */
    overlay_error = second_shown = 0;
    FM_FocalHost_changed();
    settle();
    second_shown = 1;
    FM_FocalHost_changed();
    settle();
    CHECK(FM_FocalHost_overlayShown(&second));
}

/* ---- Failures and the end --------------------------------------------------------- */

CONTRACT(the_first_failure_is_latched_and_told_to_the_open_page)
{
    both_attached();
    tap(1);
    FM_FocalHost_fail(-201);
    FM_FocalHost_fail(-202);
    settle();
    CHECK(FM_FocalHost_failed() && a.failed == -201 && !b.failed);
    CHECK(FM_FocalHost_givenToStock() && FM_FocalHost_released());
    CHECK(!press(2) && !b.open);
    CHECK(FM_FocalHost_requestOpen(&page_b) == FM_FOCAL_ERROR_FAILED);
    FM_FocalHost_clearFailure();
    tap(2);
    CHECK(FM_FocalHost_pageIsOpen(&page_b) && !FM_FocalHost_givenToStock());
}

CONTRACT(a_refused_step_fails_the_host)
{
    both_attached();
    F.refuse_posts = 1;
    FM_FocalHost_changed();
    F.refuse_posts = 0;
    FM_FocalHost_changed();
    settle();
    /* No page was open: any may have been about to. */
    CHECK(FM_FocalHost_failed());
    CHECK(a.failed == FM_FOCAL_ERROR_STEP_POST && b.failed == FM_FOCAL_ERROR_STEP_POST);
}

/* ---- The step's timer ---------------------------------------------------------- */

/* The timer's steps end with one that asks for none; how many there were. */
static unsigned int timer_steps(void)
{
    unsigned int steps;
    for (steps = 0; steps < 8 && F.timer_ms < FM_FOCAL_STEP_RUN_MS; ++steps) {
        FM_FocalFixture_timer();
        settle();
    }
    CHECK(F.timer_ms >= FM_FOCAL_STEP_RUN_MS && !FM_FocalHost_failed());
    return steps;
}

/* The task that posts a step has a lower priority than the host's: the step
 * can run to its end, and set its timer, before the post returns. X70: the
 * poster then set the timer to the step's 3 s limit, the next step was lost,
 * and stock's frame came 200 ms late after Focal gave it the display. */
CONTRACT(a_step_that_ran_inside_its_post_keeps_the_next_one)
{
    unsigned int now;
    both_attached();
    tap(1);
    now = F.now_ms;
    F.step_timer = F.preempts = 1;
    steps_wanted = 1;
    FM_FocalHost_changed();
    CHECK(!steps_wanted && F.timer_ms < 100u);
    CHECK(timer_steps() > 0);
    /* The host's task never slept: stock's keys are taken meanwhile. */
    CHECK(F.now_ms == now);
}

/* A full press that waits for the host's task goes before a layout, and
 * before the commit of one that ran. */
CONTRACT(a_layout_makes_way_for_a_full_press)
{
    unsigned int look, drawn, layouts;
    both_attached();
    tap(1);
    F.step_timer = 1;
    for (look = 1; look <= 2; ++look) {
        drawn = a.drawn;
        F.full_press = look;
        FM_FocalHost_changed();
        settle();
        CHECK(!FM_FocalHost_layoutCurrent() && (a.drawn != drawn) == (look == 2));
        CHECK(F.timer_ms < 100u && timer_steps() > 0);
        CHECK(FM_FocalHost_layoutCurrent() && FM_FocalHost_presentedSince(FM_FocalHost_requestedMark()));
    }
    /* Glyphs that arrived ask for no new revision: their layout is still
     * committed by the next step. */
    layouts = F.layouts;
    F.glyphs_arrived = 1;
    F.full_press = 2;
    FM_FocalHost_schedule();
    settle();
    CHECK(F.layouts == layouts + 1);
    (void)timer_steps();
    CHECK(F.layouts == layouts + 2);
}

/* The query that finds a released display hidden presents stock's frame. */
CONTRACT(a_released_display_is_followed_until_it_left_the_panel)
{
    static struct FM_FocalPage page;
    unsigned int step;
    page = page_a;
    page.covered = covered;
    CHECK(FM_FocalHost_attachPage(&page) == 0);
    tap(1);
    F.step_timer = F.leaves_late = is_covered = 1;
    FM_FocalHost_schedule();
    settle();
    CHECK(F.releases == 1);
    for (step = 0; step < 5; ++step) {
        CHECK(F.timer_ms < 100u && !FM_FocalHost_displayHidden());
        FM_FocalFixture_timer();
        settle();
    }
    F.leaves_late = 0;
    CHECK(timer_steps() == 1 && FM_FocalHost_displayHidden());
}

CONTRACT(a_lost_context_opens_again_once_restored)
{
    unsigned int shows;
    both_attached();
    tap(1);
    shows = F.shows;
    FM_FocalHost_contextLost();
    CHECK(a.lost == 1 && b.lost == 1 && !FM_FocalHost_contextUsable());
    FM_FocalHost_changed();
    settle();
    CHECK(F.shows == shows);
    FM_FocalHost_contextRestored();
    settle();
    CHECK(FM_FocalHost_contextUsable() && F.closes && F.shows == shows + 1);
    CHECK(FM_FocalHost_pageIsOpen(&page_a) && !FM_FocalHost_failed());
}

CONTRACT(stopping_waits_until_everything_is_given_back)
{
    unsigned int tries = 0;
    both_attached();
    tap(1);
    a.stops_left = 2;
    CHECK(FM_FocalHost_stop() != 0 && FM_FocalHost_tearingDown());
    CHECK(FM_FocalHost_attachPage(&page_b) == FM_FOCAL_ERROR_STOPPING);
    CHECK(FM_FocalHost_requestOpen(&page_b) == FM_FOCAL_ERROR_STOPPING);
    while (FM_FocalFixture_teardown()) {
        settle();
        CHECK(++tries < 10);
    }
    CHECK(tries >= 2 && !a.stops_left && !a.open);
    CHECK(FM_FocalHost_displayReleased() && FM_FocalHost_released() && F.blocks == 1);
    CHECK(FM_FocalHost_stop() == 0);
    /* Nothing starts again. */
    CHECK(!press(2));
    settle();
    CHECK(!FM_FocalHost_pageOpen() && FM_FocalHost_displayReleased());
}

UTEST_MAIN();

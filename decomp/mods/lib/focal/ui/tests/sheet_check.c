/* UIKit sheet release controls and complete Focal gesture/lifecycle checks. */
#include "focal_sheet.h"
#include "x70_glyphs.h"
#include "focal_scroll_view.h"
#include "../sheet_internal.h"
#include "utest.h"
#include "animation_host.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 375.0f
#define HEIGHT 667.0f
#define LAYERS 128
#define ELEMENTS 512
static struct Focal_DLItem items[8192];
static char text[8192];
static struct Focal_Layer layers[LAYERS];
static struct Focal_DLSpan *compact[LAYERS];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_LayerMemo roots[LAYERS];
static struct Focal_Owner owners[LAYERS];
static struct Focal_UI *ui;
static void *storage, *clay_memory;
static struct x70_glyphs glyph_cache;
static double now;
/* Whether layout measured text with estimated glyph widths. */
static int estimating;
static int estimated(void *context) { (void)context; return estimating; }
static void *allocate(unsigned int bytes) { return malloc(bytes); }
static void release(void *p) { free(p); }

struct app {
    uint32_t revision, id, scroll_id, focus_id;
    uint8_t detent;
    int requests, dismissed, body;
};
static struct app app;
static const struct Focal_SheetStyle style = {.background = {200, 200, 200, 255}, .z = 10};
static const struct Focal_ScrollViewStyle scroll_style = {0};
static void requested(void *ctx, enum Focal_SheetDetent detent)
{
    struct app *a = ctx;
    a->detent = (uint8_t)detent;
    ++a->requests;
    ++a->revision;
}
static void dismissed(void *ctx) { ++((struct app *)ctx)->dismissed; }
static void screen(const void *ctx)
{
    struct app *a = (struct app *)ctx;
    a->id = FOCAL_ID("sheet").id;
    a->scroll_id = CLAY_ID("sheet-scroll").id;
    FOCAL_SHEET("sheet", &style, .detent = a->detent, .height = 627,
                .minimized_height = 200, .scroll_id = a->scroll_id, .focus_id = a->focus_id,
                .on_detent = requested, .on_dismissed = dismissed, .context = a) {
        ++a->body;
        CLAY(CLAY_ID("sheet-strip"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(30)}}}) {}
        FOCAL_SCROLL_VIEW(CLAY_ID("sheet-scroll"), &scroll_style,
                          .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
            CLAY(CLAY_ID("sheet-content"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1500)}}}) {}
        }
    }
}
static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {.measure = Focal_LayerLayout_measureGlyphs,
        .measure_context = &glyph_cache, .estimated = estimated};
    if (ui) Focal_reset(ui);
    if (!storage) storage = calloc(1, Focal_storageSize());
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    Focal_DLArena_init(&arena, items, 8192, text, 8192);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, WIDTH, HEIGHT);
    ui = Focal_create(storage, Focal_storageSize());
    if (!ui || Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks)) return 0;
    Focal_setAllocator(ui, allocate, release);
    memset(&app, 0, sizeof app);
    estimating = 0;
    app.revision = 1;
    now = 1000;
    return 1;
}
static void frame(void)
{
    (void)Focal_frame(ui, screen, &app, app.revision, now);
    (void)Focal_animationHostDraw(ui, &tree, now);
    if (Focal_Presentation_waiting(ui)) {
        const struct Focal_FramePass *pass = Focal_captureFrame(ui);
        Focal_frameDrawn(ui, pass->sequence);
        Focal_framePresented(ui, (uint32_t)now);
        (void)Focal_captureFrame(ui);
    }
}
static void frames(int count)
{
    for (int i = 0; i < count; ++i) { now += 16; frame(); }
}
static void settle(void) { frames(80); }
static float top(void)
{
    uint16_t id = Focal_Layer_find(&tree, app.id);
    if (id == FOCAL_LAYER_NONE) return -9999;
    struct Focal_LayerMap map;
    Focal_Layer_frameMap(&tree, id, &map);
    return map.y;
}

static struct Focal_TouchReport report;
static int available;
static int read_touch(void *ctx, struct Focal_TouchReport *out)
{
    (void)ctx;
    if (!available) return 0;
    *out = report; available = 0; return 1;
}
static const struct Focal_GestureParams params = {
    .clock_per_ms = 3000, .pan_threshold = 10, .tap_movement = 10,
    .tap_max_ms = 500, .long_press_ms = 500, .long_press_slop = 10,
    .content_touch_delay_ms = 150, .velocity_previous_weight = .8f,
    .velocity_limit = 10000, .release_still_ms = 50, .prediction_ms = 0,
    .edge_width = 35, .edge_threshold = 10, .edge_corridor = 40,
    .edge_corridor_floor = 20, .edge_corridor_ms = 300,
    .swipe_fraction = .25f, .swipe_velocity = 500,
};
static void touch(uint8_t phase, float x, float y)
{
    struct Focal_TouchInput input = {read_touch, 0};
    report = (struct Focal_TouchReport){.time = (uint32_t)(now * 3000), .time_ms = now,
        .x = x, .y = y, .finger = 0, .phase = phase, .timed = 1};
    available = 1;
    struct Focal_TouchFrame touches = {.input = &input, .params = &params,
        .now = (uint32_t)(now * 3000), .now_ms = now};
    struct Focal_Event event = {.kind = FOCAL_TOUCHES, .time_ms = now, .touches = &touches};
    (void)Focal_dispatch(ui, &event);
}
static void drag(float x, float y, float distance, int hold)
{
    touch(FOCAL_TOUCH_BEGAN, x, y);
    for (int i = 1; i <= 30; ++i) {
        now += 16; touch(FOCAL_TOUCH_MOVED, x, y + distance * i / 30.0f); frame();
    }
    if (hold) { now += 300; frame(); }
    now += 16; touch(FOCAL_TOUCH_ENDED, x, y + distance); frame();
}
static void set_detent(int detent)
{
    app.detent = (uint8_t)detent; ++app.revision; frame(); settle();
}

UTEST(sheet, recorded_release_decisions)
{
    /* y, finger velocity, and outcome from ios-sheet.md, iPhone SE; offset
     * from FULL is y-40. Held releases have velocity 0 after the pause. */
    const struct { float y, velocity; enum Focal_SheetDetent expected; } cases[] = {
        {257, 0, FOCAL_SHEET_MINIMIZED}, {252, 0, FOCAL_SHEET_FULL},
        {249, 0, FOCAL_SHEET_FULL}, {264, 0, FOCAL_SHEET_MINIMIZED},
        {356, -852, FOCAL_SHEET_MINIMIZED}, {339.5f, -846, FOCAL_SHEET_FULL},
        {567, 0, FOCAL_SHEET_MINIMIZED}, {568, 0, FOCAL_SHEET_HIDDEN},
        {509.5f, 936, FOCAL_SHEET_HIDDEN},
    };
    for (unsigned int i = 0; i < sizeof cases / sizeof cases[0]; ++i)
        EXPECT_EQ(cases[i].expected, Focal__Sheet_decision(627, 200, cases[i].y - 40, cases[i].velocity));
}

UTEST(sheet, presentation_tap_dismiss_lifecycle)
{
    ASSERT_TRUE(setup());
    frame();
    EXPECT_EQ(-9999.0f, top());
    app.detent = FOCAL_SHEET_MINIMIZED; ++app.revision; frame();
    EXPECT_TRUE(top() > 650.0f);
    settle();
    EXPECT_NEAR(467.0f, top(), 0.2f);
    touch(FOCAL_TOUCH_BEGAN, 180, 475); now += 50; touch(FOCAL_TOUCH_ENDED, 180, 475); frame();
    EXPECT_EQ(FOCAL_SHEET_FULL, app.detent);
    EXPECT_NEAR(467.0f, top(), 0.2f);
    settle(); EXPECT_NEAR(40.0f, top(), 0.2f);
    set_detent(FOCAL_SHEET_HIDDEN);
    EXPECT_EQ(1, app.dismissed);
    EXPECT_EQ(-9999.0f, top());
    EXPECT_FALSE(Focal_error(ui));
}

UTEST(sheet, rises_once_its_text_is_measured)
{
    ASSERT_TRUE(setup());
    estimating = 1;
    app.detent = FOCAL_SHEET_FULL; ++app.revision; frame(); frames(50);
    EXPECT_TRUE(top() >= 666.0f);
    /* The glyphs arrive and the sheet lays out again. */
    estimating = 0; ++app.revision; frame(); settle();
    EXPECT_NEAR(40.0f, top(), 0.2f);
    EXPECT_FALSE(Focal_error(ui));
}

UTEST(sheet, rises_with_estimates_after_its_wait)
{
    ASSERT_TRUE(setup());
    estimating = 1;
    app.detent = FOCAL_SHEET_FULL; ++app.revision; frame(); frames(50);
    EXPECT_TRUE(top() >= 666.0f);
    /* No glyphs and no new layout: the wait alone ends the hold. */
    settle();
    EXPECT_NEAR(40.0f, top(), 0.2f);
    EXPECT_FALSE(Focal_error(ui));
}

UTEST(sheet, held_sheet_asks_for_no_frame)
{
    ASSERT_TRUE(setup());
    estimating = 1;
    app.detent = FOCAL_SHEET_FULL; ++app.revision; frame(); frames(2);
    EXPECT_TRUE(top() >= 666.0f);
    /* Held: no motion is pending, only the wait's end. */
    uint32_t at = 0;
    EXPECT_TRUE(!Focal_pending(ui));
    EXPECT_TRUE(Focal_motionTime(ui, &at) && at > (uint32_t)now && at <= (uint32_t)now + 1000u);
    /* The glyphs arrive: the layout that measures them starts the rise. */
    estimating = 0; ++app.revision; frame(); frames(1);
    EXPECT_TRUE(top() < 666.0f);
    settle();
    EXPECT_NEAR(40.0f, top(), 0.2f);
    EXPECT_FALSE(Focal_error(ui));
}

UTEST(sheet, drag_and_scroll_handoff)
{
    ASSERT_TRUE(setup());
    app.detent = FOCAL_SHEET_FULL; frame(); settle();
    EXPECT_NEAR(40.0f, top(), 0.2f);
    drag(180, 140, 250, 1);
    EXPECT_EQ(FOCAL_SHEET_MINIMIZED, app.detent);
    settle(); EXPECT_NEAR(467.0f, top(), 0.2f);
    EXPECT_FALSE(Focal_error(ui));
}

/* Recorded delivery times and displacement, ios-sheet.md, boundary controls.
 * These are the delivered UIKit touches, not requested gesture speed. */
struct recorded_touch { float ms, dy; uint8_t phase; };
#define D FOCAL_TOUCH_BEGAN
#define M FOCAL_TOUCH_MOVED
#define U FOCAL_TOUCH_ENDED
static const struct recorded_touch still_small[] = {
    {0,0,D},{83.333f,-3.5f,M},{100,-7.5f,M},{116.667f,-12,M},
    {133.333f,-16.5f,M},{150,-21,M},{166.667f,-25.5f,M},{183.333f,-30.5f,M},
    {200,-36,M},{216.529f,-41,M},{233.203f,-46.5f,M},{250,-51.5f,M},
    {266.514f,-57,M},{283.333f,-62.5f,M},{299.476f,-68.5f,M},{316.667f,-74,M},
    {333.333f,-79.5f,M},{350,-85,M},{366.559f,-91,M},{383.333f,-96.5f,M},
    {400,-102.5f,M},{416.667f,-108,M},{433.333f,-114,M},{450,-119.5f,M},
    {466.667f,-125,M},{483.333f,-131,M},{500,-136.5f,M},{516.584f,-142,M},
    {533.333f,-147.5f,M},{550,-153,M},{566.667f,-158.5f,M},{583.333f,-164,M},
    {600,-169.5f,M},{615.915f,-174.5f,M},{633.333f,-179.5f,M},{650,-184.5f,M},
    {666.667f,-189.5f,M},{683.333f,-194,M},{700,-198.5f,M},{716.667f,-203,M},
    {733.333f,-207,M},{750,-211,M},{766.667f,-214.5f,M},{783.333f,-217.5f,M},
    {800,-220,M},{1100,-220,U},
};
static const struct recorded_touch held_return[] = {
    {0,0,D},{83.333f,4,M},{100,8,M},{116.667f,13,M},{133.333f,18,M},
    {150,23,M},{166.667f,28.5f,M},{183.333f,34,M},{200,40,M},
    {216.179f,45.5f,M},{233.333f,51,M},{250,57,M},{266.667f,62.5f,M},
    {283.333f,68.5f,M},{300,74,M},{316.667f,79.5f,M},{333.333f,84.5f,M},
    {350,90,M},{366.667f,95,M},{383.333f,99.5f,M},{400,103.5f,M},
    {416.667f,107,M},{433.333f,110,M},{732.589f,110,U},
};
static const struct recorded_touch held_dismiss[] = {
    {0,0,D},{83.221f,4,M},{100,8,M},{116.667f,13,M},{133.333f,18,M},
    {150,23,M},{166.667f,28.5f,M},{183.333f,34,M},{200,39.5f,M},
    {216.667f,45.5f,M},{232.297f,51,M},{249.644f,57,M},{266.667f,62.5f,M},
    {283.333f,68,M},{299.762f,74,M},{316.667f,79.5f,M},{333.333f,84.5f,M},
    {350,90,M},{366.667f,95,M},{383.333f,99.5f,M},{400,104,M},
    {416.667f,107.5f,M},{433.333f,110.5f,M},{450,111,M},{750,111,U},
};
static const struct recorded_touch moving_small[] = {
    {0,0,D},{83.333f,-14,M},{100,-31.5f,M},{116.667f,-50,M},{133.333f,-69,M},
    {150,-88,M},{166.667f,-105.5f,M},{183.333f,-121,M},{200,-130,M},{200,-130,U},
};
static const struct recorded_touch moving_full[] = {
    {0,0,D},{100,-31,M},{115.648f,-49.5f,M},{150,-87.5f,M},
    {166.667f,-106,M},{200,-137.5f,M},{216.667f,-145,M},{216.667f,-145,U},
};
#undef D
#undef M
#undef U
static void replay(const struct recorded_touch *samples, unsigned int count)
{
    double start = now;
    for (unsigned int i = 0; i < count; ++i) {
        now = start + samples[i].ms;
        touch(samples[i].phase, 180, 475 + samples[i].dy);
        frame();
    }
}
UTEST(sheet, native_touch_replay)
{
    ASSERT_TRUE(setup());
    app.detent = FOCAL_SHEET_MINIMIZED; frame(); settle();
    replay(still_small, sizeof still_small / sizeof still_small[0]);
    EXPECT_EQ(FOCAL_SHEET_MINIMIZED, app.detent);
    settle();
    replay(moving_small, sizeof moving_small / sizeof moving_small[0]);
    EXPECT_EQ(FOCAL_SHEET_MINIMIZED, app.detent);
    settle();
    replay(moving_full, sizeof moving_full / sizeof moving_full[0]);
    EXPECT_EQ(FOCAL_SHEET_FULL, app.detent);
    set_detent(FOCAL_SHEET_MINIMIZED);
    replay(held_return, sizeof held_return / sizeof held_return[0]);
    EXPECT_EQ(FOCAL_SHEET_MINIMIZED, app.detent);
    settle();
    replay(held_dismiss, sizeof held_dismiss / sizeof held_dismiss[0]);
    EXPECT_EQ(FOCAL_SHEET_HIDDEN, app.detent);
    settle(); EXPECT_EQ(1, app.dismissed);
    EXPECT_FALSE(Focal_error(ui));
}

struct scroll_query { uint32_t id; int result; struct Focal_ScrollMetrics metrics; };
static void scroll_query_fn(void *ctx)
{
    struct scroll_query *q = ctx;
    q->result = Focal_ScrollView_metrics(q->id, &q->metrics);
}
static void scroll_set_fn(void *ctx)
{
    struct scroll_query *q = ctx;
    q->result = Focal_ScrollView_scrollToID(q->id, 60, 1, (uint32_t)now);
}
UTEST(sheet, content_tap_and_scrolled_handoff)
{
    ASSERT_TRUE(setup());
    app.detent = FOCAL_SHEET_MINIMIZED; frame(); settle();
    touch(FOCAL_TOUCH_BEGAN, 180, 557); now += 50; touch(FOCAL_TOUCH_ENDED, 180, 557); frame();
    EXPECT_EQ(FOCAL_SHEET_MINIMIZED, app.detent);
    set_detent(FOCAL_SHEET_FULL);
    struct scroll_query q = {.id = app.scroll_id};
    Focal_step(ui, scroll_set_fn, &q); ASSERT_TRUE(q.result);
    drag(180, 140, 250, 1);
    EXPECT_EQ(FOCAL_SHEET_FULL, app.detent);
    EXPECT_NEAR(40.0f, top(), 0.2f);
    Focal_step(ui, scroll_query_fn, &q); ASSERT_TRUE(q.result);
    EXPECT_TRUE(q.metrics.offset < 0.0f);
    EXPECT_FALSE(Focal_error(ui));
}
UTEST(sheet, rubber_band)
{
    ASSERT_TRUE(setup());
    app.detent = FOCAL_SHEET_FULL; frame(); settle();
    touch(FOCAL_TOUCH_BEGAN, 180, 48);
    now += 16; touch(FOCAL_TOUCH_MOVED, 180, 35); frame();
    now += 16; touch(FOCAL_TOUCH_MOVED, 180, 15); frame();
    now += 16; frame();
    EXPECT_NEAR(35.4f, top(), 1.1f);
    now += 300; touch(FOCAL_TOUCH_ENDED, 180, 15); frame(); settle();
    EXPECT_NEAR(40.0f, top(), 0.2f);
    EXPECT_FALSE(Focal_error(ui));
}

static void focus_root(void *ctx) { (void)ctx; Focal_focus(1, 1); }
UTEST(sheet, focus_and_reopen_during_dismissal)
{
    ASSERT_TRUE(setup());
    frame();
    Focal_step(ui, focus_root, 0);
    app.focus_id = CLAY_ID("sheet-scroll").id;
    set_detent(FOCAL_SHEET_FULL);
    EXPECT_EQ(app.focus_id, Focal_focusLayer(ui));
    set_detent(FOCAL_SHEET_MINIMIZED);
    EXPECT_EQ(1u, Focal_focusLayer(ui));
    set_detent(FOCAL_SHEET_FULL);
    EXPECT_EQ(app.focus_id, Focal_focusLayer(ui));
    app.detent = FOCAL_SHEET_HIDDEN; ++app.revision; frame();
    for (int i = 0; i < 5; ++i) { now += 16; frame(); }
    EXPECT_EQ(0, app.dismissed);
    set_detent(FOCAL_SHEET_FULL);
    EXPECT_EQ(0, app.dismissed);
    EXPECT_EQ(app.focus_id, Focal_focusLayer(ui));
    EXPECT_NEAR(40.0f, top(), .2f);
    set_detent(FOCAL_SHEET_HIDDEN);
    EXPECT_EQ(1, app.dismissed);
    EXPECT_EQ(1u, Focal_focusLayer(ui));
    EXPECT_FALSE(Focal_error(ui));
}

UTEST(sheet, declaration_interrupts_drag)
{
    ASSERT_TRUE(setup());
    app.detent = FOCAL_SHEET_MINIMIZED; frame(); settle();
    touch(FOCAL_TOUCH_BEGAN, 180, 475);
    now += 16; touch(FOCAL_TOUCH_MOVED, 180, 440); frame();
    now += 16; touch(FOCAL_TOUCH_MOVED, 180, 400); frame();
    /* The drag was recognized: the finger went up 75 from inside the
     * minimized sheet (its top is 667 - 200), and the sheet followed, past
     * the 10 px pan threshold and no further than the finger. */
    const float dragged = top();
    EXPECT_LT(dragged, 467.0f - 10.0f);
    EXPECT_GE(dragged, 467.0f - 75.0f);
    app.detent = FOCAL_SHEET_FULL; ++app.revision; frame();
    now += 16; touch(FOCAL_TOUCH_MOVED, 180, 500); frame();
    /* The declaration took the sheet from the finger: the finger is now 100
     * below where it was, and the sheet went on up toward full. */
    EXPECT_LT(top(), dragged);
    now += 16; touch(FOCAL_TOUCH_ENDED, 180, 500); frame();
    EXPECT_EQ(0, app.requests);
    settle();
    EXPECT_NEAR(40.0f, top(), .2f);
    EXPECT_FALSE(Focal_error(ui));
}

UTEST(sheet, upward_scroll_and_offset_survives_minimize)
{
    ASSERT_TRUE(setup());
    app.detent = FOCAL_SHEET_FULL; frame(); settle();
    drag(180, 180, -100, 1);
    EXPECT_EQ(FOCAL_SHEET_FULL, app.detent);
    EXPECT_NEAR(40.0f, top(), .2f);
    struct scroll_query q = {.id = app.scroll_id};
    Focal_step(ui, scroll_query_fn, &q); ASSERT_TRUE(q.result);
    EXPECT_TRUE(q.metrics.offset > 50.0f);
    float offset = q.metrics.offset;
    set_detent(FOCAL_SHEET_MINIMIZED);
    set_detent(FOCAL_SHEET_FULL);
    Focal_step(ui, scroll_query_fn, &q); ASSERT_TRUE(q.result);
    EXPECT_NEAR(offset, q.metrics.offset, .2f);
    EXPECT_FALSE(Focal_error(ui));
}

UTEST_MAIN()

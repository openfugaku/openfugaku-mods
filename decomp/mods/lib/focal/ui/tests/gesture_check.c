/* Touch recognizer checks (include/focal_gesture.h). The page has a title
 * with a button (a tap) and a pad: a child element and its layer, either of
 * which may carry a horizontal or vertical pan. Below it, an edge-pan
 * container holds a scroll view of 40 rows of a lazy list. A viewport-fixed
 * child shares its pan; a root-floating child escapes it. Touches are scripted
 * delivered in a touch frame, before each layout frame. */
#include "focal_lazy_list.h"
#include "animation_host.h"
#include "x70_glyphs.h"
#include "utest.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 720.0f
#define HEIGHT 480.0f
#define TITLE 40.0f
#define BUTTON 120.0f
#define ROW 40.0f
#define ROWS 40u
#define LAYERS 128
#define ITEMS 8192
#define TEXT_BYTES 8192
#define ELEMENTS 256
#define QUEUE 64
#define ENTRIES 512
/* The title row's horizontal value strip: one value per viewport. */
#define STRIP 200.0f
#define STRIP_VALUES 10u


static struct Focal_DLItem items[ITEMS];
static char text[TEXT_BYTES];
static struct Focal_Layer layers[LAYERS];
static struct Focal_DLSpan *compact[LAYERS];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_LayerMemo roots[LAYERS];
static struct Focal_Owner owners[LAYERS];
static struct Focal_UI *ui;
static void *ui_storage;
static int make_ui(void)
{
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    ui = Focal_create(ui_storage, Focal_storageSize());
    return ui != 0;
}
static unsigned int live_blocks;
static void *test_allocate(unsigned int bytes)
{
    void *block = malloc(bytes);
    if (block) ++live_blocks;
    return block;
}
static void test_release(void *block)
{
    if (block) --live_blocks;
    free(block);
}
static struct x70_glyphs glyph_cache;
static void *clay_memory;

static int setup(void);

static const struct Focal_GestureParams params = {
    .clock_per_ms = 3000.0f, .pan_threshold = 17.6687f, .tap_movement = 17.6687f, .tap_max_ms = 1500.0f,
    .long_press_ms = 50.0f, .long_press_slop = 17.6687f, .content_touch_delay_ms = 150.0f,
    .velocity_previous_weight = 0.8f, .velocity_limit = 20000.0f, .release_still_ms = 50.0f,
    .prediction_ms = 20.0f, .edge_width = 35.337f, .edge_threshold = 26.503f,
    .edge_corridor = 79.687f, .edge_corridor_floor = 35.337f, .edge_corridor_ms = 500.0f,
    .swipe_fraction = 0.1f, .swipe_velocity = 550.0f};

static struct Focal_ScrollViewStyle scroll_style = {
    5.0f, 3.0f, 36.0f, {255, 255, 255, 128}};

/* ---- The app ----------------------------------------------------------- */

enum who { WHO_BUTTON, WHO_CHILD, WHO_PARENT, WHO_EDGE, WHO_PINCH, WHO_PRESS };
enum relation { RELATION_NONE, RELATION_SIMULTANEOUS, RELATION_REQUIRE_FAILURE };

enum { AXIS_HORIZONTAL = 1, AXIS_VERTICAL = 2 };

struct model {
    uint32_t revision;
    int show_button, show_float, float_at_root;
    /* The button's SHOULD_RECEIVE answer. */
    int button_receives;
    /* The child element's pan and the axis it accepts in SHOULD_BEGIN (0:
     * none), and the parent layer's horizontal pan. */
    uint8_t child_axis;
    int parent_pan;
    /* A tap on the layer around the list, as a sheet's dismiss tap. */
    int tap_around;
    enum relation relation;
    /* SHOULD_BEGIN answers of the child and parent pans. */
    int child_begins, parent_begins;
    /* The child pan cancels the gesture from inside its BEGAN action. */
    int cancel_on_begin;
    uint32_t initial_focus;
    int selected;
    /* The title row is a horizontal strip of values beside the pad, as a Q
     * tile's; the pad's pan drives the strip with `follow`. */
    int strip, follow;
    uint32_t strip_initial, strip_serial;
    int strip_settles;
    float strip_layout_offset;
    float strip_width; /* of the viewport and each value; 0 is STRIP */
    int strip_focus; /* the strip's latest on_focus, or -1 */
    unsigned strip_focus_calls;
    /* Taps attached to elements that never draw, ahead of the button's. */
    unsigned int extra_taps;
    int hover, pinch, custom_slop, press, press_pan;
    /* The page declares no recognizer at all (a shooting layer). */
    int bare;
};

static const struct model defaults = {
    .revision = 1, .show_button = 1, .button_receives = 1,
    .child_axis = AXIS_HORIZONTAL, .child_begins = 1, .parent_begins = 1,
    .initial_focus = 3, .selected = -1, .strip_focus = -1};

static struct model model;

static void row(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .interactive = true}) {}
}

static float row_height(const void *context, uint32_t index)
{
    (void)context;
    (void)index;
    return ROW;
}

static void on_select(void *context, uint32_t index)
{
    ((struct model *)context)->selected = (int)index;
}

static float strip_width(const struct model *m)
{
    return m->strip_width > 0.0f ? m->strip_width : (float)STRIP;
}

/* One value fills the strip as last laid out, as the Quick Menu's does: a
 * resize reaches the rows after it reached the viewport. */
static float strip_pitch(const void *context, uint32_t index)
{
    float width = Focal_Layer_width(CLAY_ID("strip").id);
    (void)index;
    return width > 0.0f ? width : strip_width(context);
}

static void strip_focus(void *context, uint32_t index)
{
    struct model *m = context;
    m->strip_focus = (int)index;
    ++m->strip_focus_calls;
}

static struct Focal_ScrollView *strip_state(void);

/* The log of recognizer calls the checks inspect. */
struct entry {
    int who;
    uint8_t phase, kind, swipe;
    uint32_t element, attached;
    float translation_x, translation_y, presented_y, velocity_x, velocity_y, scale;
    double ms, action_ms;
};
static struct entry entries[ENTRIES];
static unsigned entry_count;
static int *current_result;
static unsigned hover_count;
static uint8_t hover_phases[8];
static float hover_local_x[8], hover_local_y[8];

static int hover_action(void *context, const struct Focal_Gesture *g)
{
    (void)context;
    if (hover_count < 8) {
        hover_phases[hover_count] = g->phase;
        hover_local_x[hover_count] = g->local_x;
        hover_local_y[hover_count] = g->local_y;
    }
    ++hover_count;
    return 1;
}

static void record(int who, const struct Focal_Gesture *g)
{
    struct entry *e;
    int *utest_result = current_result;
    if (entry_count == ENTRIES) {
        EXPECT_TRUE(0);
        return;
    }
    e = &entries[entry_count++];
    e->who = who;
    e->phase = g->phase;
    e->kind = g->kind;
    e->swipe = g->swipe;
    e->element = g->element;
    e->attached = g->attached;
    e->translation_x = g->translation_x;
    e->translation_y = g->translation_y;
    e->presented_y = g->presented_y;
    e->velocity_x = g->velocity_x;
    e->velocity_y = g->velocity_y;
    e->scale = g->scale;
    e->ms = g->time_ms;
    e->action_ms = Focal_nowMs();
}

static unsigned tally(int who, int phase)
{
    unsigned i, n = 0;
    for (i = 0; i < entry_count; ++i)
        n += entries[i].who == who && entries[i].phase == phase;
    return n;
}

/* Index of the nth (0-based) entry of `who` in `phase`, or -1. */
static int nth_index(int who, int phase, unsigned nth)
{
    unsigned i;
    for (i = 0; i < entry_count; ++i) {
        if (entries[i].who == who && entries[i].phase == phase) {
            if (nth == 0) return (int)i;
            --nth;
        }
    }
    return -1;
}

/* Index of the entry of `who` in `phase` at `ms`, or -1. */
static int index_at(int who, int phase, double ms)
{
    unsigned i;
    for (i = 0; i < entry_count; ++i)
        if (entries[i].who == who && entries[i].phase == phase &&
            fabs(entries[i].ms - ms) < 0.001)
            return (int)i;
    return -1;
}

/* Whether the pan's translation lies along `axis`. */
static int along(const struct Focal_Gesture *g, uint8_t axis)
{
    float x = fabsf(g->translation_x), y = fabsf(g->translation_y);
    return axis == AXIS_HORIZONTAL ? x > y : y >= x;
}

static int respond(int who, const struct Focal_Gesture *g,
                   int begins, uint8_t axis)
{
    record(who, g);
    if (g->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (g->phase == FOCAL_GESTURE_SHOULD_BEGIN) return begins && along(g, axis);
    if (g->phase == FOCAL_GESTURE_BEGAN && who == WHO_CHILD && model.cancel_on_begin)
        Focal_Gesture_cancel();
    return 1;
}

static int button_action(void *context, const struct Focal_Gesture *g) {
    (void)context;
    record(WHO_BUTTON, g);
    return g->phase != FOCAL_GESTURE_SHOULD_RECEIVE || model.button_receives;
}

static int child_action(void *context, const struct Focal_Gesture *g) {
    (void)context;
    return respond(WHO_CHILD, g, model.child_begins, model.child_axis);
}

static int parent_action(void *context, const struct Focal_Gesture *g) {
    (void)context;
    if (model.follow && strip_state() && g->phase >= FOCAL_GESTURE_BEGAN)
        (void)Focal_ScrollView_follow(strip_state(), g);
    return respond(WHO_PARENT, g, model.parent_begins, AXIS_HORIZONTAL);
}

static int edge_action(void *context, const struct Focal_Gesture *g) {
    (void)context;
    return respond(WHO_EDGE, g, 1, AXIS_HORIZONTAL);
}

static int pinch_action(void *context, const struct Focal_Gesture *g)
{
    (void)context;
    record(WHO_PINCH, g);
    return 1;
}

static int press_action(void *context, const struct Focal_Gesture *g)
{
    (void)context;
    record(WHO_PRESS, g);
    return 1;
}

static int around_taps;
static int around_tap(void *context, const struct Focal_Gesture *gesture)
{
    (void)context;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) ++around_taps;
    return 1;
}

/* The recognizers of the page; declared again by every layout of the root. */
static void declare_gestures(const struct model *m)
{
    uint16_t child = FOCAL_GESTURE_NONE, parent = FOCAL_GESTURE_NONE;
    for (unsigned int i = 0; i < m->extra_taps; ++i)
        (void)Focal_Gesture_attach(CLAY_IDI("extra", i).id, FOCAL_GESTURE_TAP, 0,
                                    button_action, 0);
    if (m->show_button)
        (void)Focal_Gesture_attach(CLAY_ID("button").id, FOCAL_GESTURE_TAP, 0,
                                    button_action, 0);
    if (m->press)
        (void)Focal_Gesture_attach(CLAY_ID("button").id, FOCAL_GESTURE_PRESS, 0,
                                    press_action, 0);
    if (m->press_pan)
        (void)Focal_Gesture_attach(CLAY_ID("button").id, FOCAL_GESTURE_PAN, 0,
                                    parent_action, 0);
    if (m->hover)
        (void)Focal_Gesture_attach(CLAY_ID("button").id, FOCAL_GESTURE_HOVER, 0,
                                    hover_action, 0);
    if (m->pinch) {
        (void)Focal_Gesture_attach(CLAY_ID("button").id, FOCAL_GESTURE_PINCH, 0,
                                    pinch_action, 0);
        (void)Focal_Gesture_attach(CLAY_ID("pad").id, FOCAL_GESTURE_PINCH, 0,
                                    pinch_action, 0);
    }
    (void)Focal_Gesture_attach(CLAY_ID("edge").id, FOCAL_GESTURE_EDGE_PAN, 0,
                                edge_action, 0);
    if (m->tap_around)
        (void)Focal_Gesture_attach(CLAY_ID("edge").id, FOCAL_GESTURE_TAP, 0,
                                    around_tap, 0);
    if (m->child_axis)
        child = Focal_Gesture_attach(CLAY_ID("pad_child").id, FOCAL_GESTURE_PAN, 0,
                                      child_action, 0);
    if (m->custom_slop) Focal_Gesture_panSlop(child, 8, 4);
    if (m->parent_pan)
        parent = Focal_Gesture_attach(CLAY_ID("pad").id, FOCAL_GESTURE_PAN, 0,
                                       parent_action, 0);
    if (child != FOCAL_GESTURE_NONE && parent != FOCAL_GESTURE_NONE) {
        if (m->relation == RELATION_SIMULTANEOUS)
            Focal_Gesture_simultaneous(child, parent);
        else if (m->relation == RELATION_REQUIRE_FAILURE)
            Focal_Gesture_requireFailure(child, parent);
    }
}

static void page(const void *props)
{
    struct model *m = (struct model *)props;
    if (m->bare) {
        CLAY(CLAY_ID("page"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
        return;
    }
    declare_gestures(m);
    CLAY(CLAY_ID("page"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                                      .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
        CLAY(CLAY_ID("title"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(TITLE)}}}) {
            if (m->strip) {
                const struct Focal_ScrollViewStyle across = {
                    .horizontal = 1,
                };
                FOCAL_SCROLL_VIEW(CLAY_ID("strip"), &across,
                                   .sizing = {CLAY_SIZING_FIXED(strip_width(m)), CLAY_SIZING_GROW(0)}) {
                    if (m->strip_layout_offset)
                        Focal_ScrollView_scrollTo(Focal_ScrollView_current(),
                                                  m->strip_layout_offset, 1, 0);
                    Focal_LazyList(CLAY_ID("strip_values"), &(struct Focal_LazyListProps){
                        .count = STRIP_VALUES, .row_length = strip_pitch, .row = row,
                        .on_focus = strip_focus, .context = m, .centered_focus = 1,
                        .settle_pan = m->strip_settles,
                        .focus = {.index = m->strip_initial, .serial = m->strip_serial}});
                }
            }
            if (m->show_button) {
                CLAY(CLAY_ID("button"), {.layout = {.sizing = {CLAY_SIZING_FIXED(BUTTON),
                                                              CLAY_SIZING_GROW(0)}},
                                         .interactive = true}) {}
            }
            FOCAL_LAYER(CLAY_ID("pad"), .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}) {
                CLAY(CLAY_ID("pad_child"), {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                                 CLAY_SIZING_GROW(0)}},
                                            .interactive = true}) {}
            }
        }
        FOCAL_LAYER(CLAY_ID("edge"), .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}) {
            FOCAL_SCROLL_VIEW(CLAY_ID("scroll"), &scroll_style,
                               .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                Focal_LazyList(CLAY_ID("rows"), &(struct Focal_LazyListProps){
                    .count = ROWS, .row_length = row_height, .row = row,
                    .on_select = on_select, .context = m,
                    .focus_margin = ROW, .tap_focuses_first = 1,
                    .focus = {.index = m->initial_focus}});
                /* Fixed over the rows, in the scroll view itself. */
                if (m->show_float) {
                    Focal_ScrollView_endContent();
                    FOCAL_LAYER(CLAY_ID("float"),
                              .layout = {.sizing = {CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(100)}},
                              .interactive = true,
                              .floating = {.attachTo = m->float_at_root ?
                                  CLAY_ATTACH_TO_ROOT : CLAY_ATTACH_TO_PARENT,
                                           .zIndex = 1, .offset = {.x = 300, .y = 200}}) {}
                }
            }
        }
    }
}

/* ---- Scripted input and frames ------------------------------------------- */

struct queued {
    struct Focal_TouchReport report;
    int lost;
};
static struct queued queue[QUEUE];
static unsigned queued_count, queued_next;
static double now;
struct stock_decision_log {
    unsigned int calls, identity;
    int claimed, accepted;
};
static struct stock_decision_log stock_decision;

static int decide_stock_contact(void *context, unsigned int identity, int claimed)
{
    struct stock_decision_log *log = context;
    ++log->calls;
    log->identity = identity;
    log->claimed = claimed;
    return log->accepted;
}

static int read_report(void *context, struct Focal_TouchReport *out)
{
    struct queued *q;
    (void)context;
    if (queued_next == queued_count) return 0;
    q = &queue[queued_next++];
    if (q->lost) return -1;
    *out = q->report;
    return 1;
}

static const struct Focal_TouchInput input = {read_report, 0};

static uint32_t clock_of(double ms)
{
    return (uint32_t)(ms * (double)params.clock_per_ms);
}

static void queue_report(uint8_t finger, uint8_t phase, float x, float y, double ms)
{
    struct queued *q;
    int *utest_result = current_result;
    if (queued_count == QUEUE) {
        EXPECT_TRUE(0);
        return;
    }
    q = &queue[queued_count++];
    memset(q, 0, sizeof *q);
    q->report.time = clock_of(ms);
    q->report.time_ms = ms;
    q->report.x = x;
    q->report.y = y;
    q->report.finger = finger;
    q->report.phase = phase;
    q->report.timed = 1;
}

static void touch_down(float x, float y, double ms)
{
    queue_report(0, FOCAL_TOUCH_BEGAN, x, y, ms);
}

static void touch_stock_down(float x, float y, double ms, unsigned int identity,
                             int accepted)
{
    struct Focal_TouchReport *report;
    queue_report(0, FOCAL_TOUCH_BEGAN, x, y, ms);
    report = &queue[queued_count - 1].report;
    stock_decision = (struct stock_decision_log){.accepted = accepted};
    report->stock_contact_held = 1;
    report->stock_contact_identity = identity;
    report->stock_contact_decide = decide_stock_contact;
    report->stock_contact_context = &stock_decision;
}

static void touch_move(float x, float y, double ms)
{
    queue_report(0, FOCAL_TOUCH_MOVED, x, y, ms);
}

static void touch_up(float x, float y, double ms)
{
    queue_report(0, FOCAL_TOUCH_ENDED, x, y, ms);
}

/* One display refresh at `ms`: the touch frame with the queued reports, then
 * the layout and motion frame. `presented_ms` is when it is shown; 0 unknown. */
static void step(double ms, double presented_ms)
{
    struct Focal_Event event;
    struct Focal_TouchFrame frame;
    memset(&event, 0, sizeof event);
    frame.input = &input;
    frame.params = &params;
    frame.now = clock_of(ms);
    frame.now_ms = ms;
    frame.presentation = presented_ms > 0.0 ? clock_of(presented_ms) : 0;
    event.kind = FOCAL_TOUCHES;
    event.time_ms = ms;
    event.touches = &frame;
    now = ms;
    (void)Focal_dispatch(ui, &event);
    queued_count = queued_next = 0;
    (void)Focal_frame(ui, page, &model, model.revision, ms);
    (void)Focal_animationHostDraw(ui, &tree, ms);
}

/* Frames every `interval` ms after `from`, up to and including `to`. */
static void hold(double from, double to, double interval)
{
    double t;
    for (t = from + interval; t <= to + 0.001; t += interval) step(t, 0.0);
}

/* A fresh toolkit with `config`, laid out at 1000 ms. */
static void begin(int *utest_result, const struct model *config)
{
    current_result = utest_result;
    Focal_reset(ui);
    model = *config;
    entry_count = 0;
    queued_count = queued_next = 0;
    stock_decision = (struct stock_decision_log){0};
    step(1000.0, 0.0);
    EXPECT_TRUE(!Focal_error(ui));
}

/* Change the page's declarations: the root lays out again. */
static void change(const struct model *config)
{
    uint32_t revision = model.revision + 1;
    model = *config;
    model.revision = revision;
}

static struct Focal_ScrollView *scroll_state(void)
{
    uint16_t index = Focal_Layer_find(&tree, CLAY_ID("scroll").id);
    return index == FOCAL_LAYER_NONE ? 0 : owners[index].state;
}

static struct Focal_ScrollView *strip_state(void)
{
    uint16_t index = Focal_Layer_find(&tree, CLAY_ID("strip").id);
    return index == FOCAL_LAYER_NONE ? 0 : owners[index].state;
}

static struct Focal_LazyList *list_state(void)
{
    uint16_t index = Focal_Layer_find(&tree, CLAY_ID("rows").id);
    return index == FOCAL_LAYER_NONE ? 0 : owners[index].state;
}

/* ---- Checks ------------------------------------------------------------ */

/* A tap on the button: PRESSED at the touch-down's frame, RECOGNIZED once on
 * the lift. */
UTEST(gesture, button_tap)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    int pressed, recognized;
    begin(utest_result, &config);
    touch_down(30.0f, 20.0f, 1000.0);
    step(1000.0, 0.0);
    pressed = nth_index(WHO_BUTTON, FOCAL_GESTURE_PRESSED, 0);
    EXPECT_TRUE(pressed >= 0 && entries[pressed].ms == 1000.0);
    touch_up(33.0f, 20.0f, 1050.0);
    step(1066.0, 0.0);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED) == 1);
    recognized = nth_index(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED, 0);
    EXPECT_TRUE(recognized >= 0 && entries[recognized].action_ms == 1050.0);
    EXPECT_TRUE(recognized >= 0 && entries[recognized].element == CLAY_ID("button").id &&
           entries[recognized].attached == CLAY_ID("button").id);
}

UTEST(gesture, press_feedback_tracks_after_tap_slop_and_leaves_tap_available)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.press = 1;
    begin(utest_result, &config);
    touch_down(60.0f, 20.0f, 1000.0);
    step(1000.0, 0.0);
    touch_move(89.0f, 20.0f, 1020.0);
    step(1020.0, 0.0);
    const int moved = nth_index(WHO_PRESS, FOCAL_GESTURE_CHANGED, 0);
    ASSERT_GE(moved, 0);
    EXPECT_NEAR(29.0f, entries[moved].translation_x, 0.001);
    touch_up(89.0f, 20.0f, 1060.0);
    step(1060.0, 0.0);
    EXPECT_EQ(1, tally(WHO_PRESS, FOCAL_GESTURE_UNPRESSED));
    EXPECT_EQ(0, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));

    begin(utest_result, &config);
    touch_down(60.0f, 20.0f, 1100.0);
    step(1100.0, 0.0);
    touch_up(60.0f, 20.0f, 1160.0);
    step(1160.0, 0.0);
    EXPECT_EQ(1, tally(WHO_PRESS, FOCAL_GESTURE_UNPRESSED));
    EXPECT_EQ(1, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));

    config.press_pan = 1;
    begin(utest_result, &config);
    touch_down(60.0f, 20.0f, 1200.0);
    step(1200.0, 0.0);
    touch_move(89.0f, 20.0f, 1240.0);
    step(1240.0, 0.0);
    EXPECT_EQ(1, tally(WHO_PRESS, FOCAL_GESTURE_UNPRESSED));
    EXPECT_EQ(1, tally(WHO_PARENT, FOCAL_GESTURE_BEGAN));
    EXPECT_EQ(0, tally(WHO_PRESS, FOCAL_GESTURE_CHANGED));
}

UTEST(gesture, pointer_hover_attachment)
{
    struct Focal_Event event = {0};
    struct model config = defaults;
    begin(utest_result, &config);
    config.hover = 1;
    change(&config);
    step(1100.0, 0.0);
    hover_count = 0;
    event.kind = FOCAL_POINTER_HOVER;
    event.pointer_inside = 1;
    event.pointer_x = 30.0f;
    event.pointer_y = 20.0f;
    event.time_ms = 1110.0;
    (void)Focal_dispatch(ui, &event);
    event.pointer_x = 40.0f;
    event.time_ms = 1120.0;
    (void)Focal_dispatch(ui, &event);
    EXPECT_EQ(2, hover_count);
    EXPECT_EQ(FOCAL_GESTURE_CHANGED, hover_phases[0]);
    EXPECT_EQ(FOCAL_GESTURE_CHANGED, hover_phases[1]);
    EXPECT_NEAR(40.0f, hover_local_x[1], 0.01f);
    EXPECT_NEAR(20.0f, hover_local_y[1], 0.01f);
    event.pointer_inside = 0;
    event.time_ms = 1130.0;
    (void)Focal_dispatch(ui, &event);
    EXPECT_EQ(3, hover_count);
    EXPECT_EQ(FOCAL_GESTURE_ENDED, hover_phases[2]);
    touch_down(30.0f, 20.0f, 1140.0);
    step(1140.0, 0.0);
    EXPECT_EQ(3, hover_count);
}

/* Stock contacts wait for this frame's hit-test. Focal claims only when a
 * recognizer accepts the hit; a stale decision must not run its actions. */
UTEST(gesture, stock_contact_frame_decision)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    begin(utest_result, &config);
    touch_stock_down(30.0f, 20.0f, 1000.0, 41, 1);
    step(1000.0, 0.0);
    EXPECT_TRUE(stock_decision.calls == 1 && stock_decision.identity == 41 &&
                stock_decision.claimed == 1);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_PRESSED) == 1);
    touch_up(30.0f, 20.0f, 1050.0);
    step(1050.0, 0.0);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED) == 1);

    struct model unclaimed = defaults;
    unclaimed.child_axis = 0;
    begin(utest_result, &unclaimed);
    touch_stock_down(500.0f, 20.0f, 1000.0, 42, 1);
    step(1000.0, 0.0);
    EXPECT_TRUE(stock_decision.calls == 1 && stock_decision.identity == 42 &&
                stock_decision.claimed == 0);
    EXPECT_TRUE(entry_count == 0);
    touch_up(500.0f, 20.0f, 1050.0);
    step(1050.0, 0.0);

    begin(utest_result, &config);
    touch_stock_down(30.0f, 20.0f, 1000.0, 43, 0);
    step(1000.0, 0.0);
    EXPECT_TRUE(stock_decision.calls == 1 && stock_decision.identity == 43 &&
                stock_decision.claimed == 1);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_PRESSED) == 0);
    touch_up(30.0f, 20.0f, 1050.0);
    step(1050.0, 0.0);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED) == 0);
}

/* A page with far more recognizers than the table first holds still taps
 * its button: the table grows and keeps every handle. */
UTEST(gesture, many_recognizers_grow_the_table)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    config.extra_taps = 150;
    begin(utest_result, &config);
    EXPECT_GE(Focal_GestureAttachment_peak(ui), 151u);
    EXPECT_EQ(0, Focal_error(ui));
    touch_down(30.0f, 20.0f, 1000.0);
    step(1000.0, 0.0);
    touch_up(31.0f, 20.0f, 1050.0);
    step(1050.0, 0.0);
    EXPECT_EQ(1, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));
}

/* A UI that stays mounted after its recognizers go (a picker closing over
 * a shooting layer that declares none) gives the attachment table back, as
 * Focal_reset would; the next page that attaches allocates it again. */
UTEST(gesture, table_released_when_no_attachment_is_left)
{
    ASSERT_TRUE(setup());

    struct model config = defaults, bare = defaults;
    bare.bare = 1;
    begin(utest_result, &bare);
    const unsigned int without = live_blocks;

    change(&defaults);
    step(1100.0, 0.0);
    EXPECT_GT(live_blocks, without);

    change(&bare);
    step(1200.0, 0.0);
    EXPECT_EQ(without, live_blocks);

    /* Attached again, the page taps as before. */
    change(&config);
    step(1300.0, 0.0);
    touch_down(30.0f, 20.0f, 1400.0);
    step(1400.0, 0.0);
    touch_up(31.0f, 20.0f, 1450.0);
    step(1450.0, 0.0);
    EXPECT_EQ(1, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));
}

/* A gesture in progress keeps the emptied table until its fingers lift. */
UTEST(gesture, table_kept_until_the_gesture_ends)
{
    ASSERT_TRUE(setup());

    struct model bare = defaults;
    bare.bare = 1;
    begin(utest_result, &bare);
    const unsigned int without = live_blocks;
    change(&defaults);
    step(1010.0, 0.0);
    touch_down(30.0f, 20.0f, 1020.0);
    step(1020.0, 0.0);
    EXPECT_EQ(1, tally(WHO_BUTTON, FOCAL_GESTURE_PRESSED));
    change(&bare);
    step(1040.0, 0.0);
    EXPECT_EQ(without + 1u, live_blocks);
    touch_up(30.0f, 20.0f, 1070.0);
    step(1070.0, 0.0);
    EXPECT_EQ(without, live_blocks);
    EXPECT_EQ(0, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));
}

/* A move of 18 px fails the tap after its press; 17 px still taps. */
UTEST(gesture, tap_slop)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    int pressed, unpressed;
    begin(utest_result, &config);
    touch_down(30.0f, 20.0f, 1000.0);
    step(1000.0, 0.0);
    touch_move(48.0f, 20.0f, 1020.0);
    step(1020.0, 0.0);
    touch_up(48.0f, 20.0f, 1040.0);
    step(1040.0, 0.0);
    pressed = nth_index(WHO_BUTTON, FOCAL_GESTURE_PRESSED, 0);
    unpressed = nth_index(WHO_BUTTON, FOCAL_GESTURE_UNPRESSED, 0);
    EXPECT_TRUE(pressed >= 0 && unpressed > pressed);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED) == 0);

    begin(utest_result, &config);
    touch_down(30.0f, 20.0f, 1000.0);
    step(1000.0, 0.0);
    touch_move(47.0f, 20.0f, 1020.0);
    step(1020.0, 0.0);
    touch_up(47.0f, 20.0f, 1040.0);
    step(1040.0, 0.0);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED) == 1);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_UNPRESSED) == 0);
}

/* A tap under the scroll view presses its row only after the content delay,
 * with the finger still; the lift selects the focused row. */
UTEST(gesture, row_tap)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    struct Focal_LazyList *list;
    double down = 1000.0, first = -1.0, t;
    begin(utest_result, &config);
    list = list_state();
    EXPECT_TRUE(list && list->focused == 3);
    if (!list) return;
    touch_down(300.0f, TITLE + 3.5f * ROW, down);
    step(down, 0.0);
    for (t = down + 10.0; t < down + 200.0; t += 10.0) {
        step(t, 0.0);
        if (t < down + 150.0)
            EXPECT_TRUE(list->pressed == 0);
        if (list->pressed && first < 0.0) {
            first = t - down;
            EXPECT_TRUE(list->pressed == 4);
        }
    }
    EXPECT_TRUE(first >= 150.0 && first < 160.0);
    touch_up(300.0f, TITLE + 3.5f * ROW, down + 200.0);
    step(down + 200.0, 0.0);
    EXPECT_TRUE(model.selected == 3);
    EXPECT_TRUE(list->pressed == 0);
}

/* A vertical drag over a pressable row scrolls, and the row tap is never
 * recognized; a lift 20 ms after the last move keeps the momentum. */
UTEST(gesture, scroll_beats_row_tap)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    struct Focal_ScrollView *view;
    struct Focal_LazyList *list;
    double base = 1000.0, t;
    float offset_at_lift;
    begin(utest_result, &config);
    view = scroll_state();
    list = list_state();
    ASSERT_TRUE(view && list);
    touch_down(300.0f, 300.0f, base);
    step(base, 0.0);
    touch_move(300.0f, 290.0f, base + 20.0);
    step(base + 20.0, 0.0);
    touch_move(300.0f, 270.0f, base + 40.0);
    step(base + 40.0, 0.0);
    touch_move(300.0f, 240.0f, base + 60.0);
    step(base + 60.0, 0.0);
    EXPECT_TRUE(view->physics.offset > 0.0f);
    EXPECT_TRUE(list->pressed == 0);
    offset_at_lift = view->physics.offset;
    touch_up(300.0f, 240.0f, base + 80.0);
    step(base + 80.0, 0.0);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_FLING);
    for (t = base + 100.0; t <= base + 260.0; t += 20.0) step(t, 0.0);
    EXPECT_TRUE(view->physics.offset > offset_at_lift + 10.0);
    EXPECT_TRUE(model.selected == -1);
}

/* A tap on a list that still coasts only stops it: neither its row nor a tap
 * around the list (a sheet's dismissal) takes the touch. In the fling's slow
 * tail the tap is the row's. */
static void tap_while_coasting(int *utest_result, int tail)
{
    struct model config = defaults;
    struct Focal_ScrollView *view;
    double t;
    config.tap_around = 1;
    begin(utest_result, &config);
    around_taps = 0;
    view = scroll_state();
    ASSERT_TRUE(view);
    touch_down(300.0f, 300.0f, 1000.0);
    step(1000.0, 0.0);
    touch_move(300.0f, 285.0f, 1020.0);
    step(1020.0, 0.0);
    touch_move(300.0f, 275.0f, 1040.0);
    step(1040.0, 0.0);
    touch_up(300.0f, 265.0f, 1060.0);
    step(1060.0, 0.0);
    for (t = 1080.0; t < 6000.0 && view->physics.phase == FOCAL_SCROLL_FLING; t += 20.0) {
        if (t > 1100.0 && (!tail || view->physics.velocity < 80.0f)) break;
        step(t, 0.0);
    }
    ASSERT_TRUE(view->physics.phase == FOCAL_SCROLL_FLING);
    touch_down(300.0f, 300.0f, t);
    step(t, 0.0);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_REST);
    touch_up(300.0f, 300.0f, t + 60.0);
    step(t + 60.0, 0.0);
    EXPECT_TRUE(around_taps == 0);
    if (tail) EXPECT_TRUE(list_state()->focused != 3 || model.selected != -1);
    else EXPECT_TRUE(list_state()->focused == 3 && model.selected == -1);
}

UTEST(gesture, tap_on_coasting_list_only_stops_it)
{
    ASSERT_TRUE(setup());
    tap_while_coasting(utest_result, 0);
}

UTEST(gesture, tap_in_fling_tail_reaches_the_row)
{
    ASSERT_TRUE(setup());
    tap_while_coasting(utest_result, 1);
}

/* A long press on the indicator's strip scrubs; elsewhere it does nothing. */
UTEST(gesture, strip_scrub)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    struct Focal_ScrollView *view;
    double base = 1000.0;
    float before;

    config.initial_focus = 0;

    begin(utest_result, &config);
    view = scroll_state();
    if (!view) return;
    touch_down(716.0f, 300.0f, base);
    step(base, 0.0);
    hold(base, base + 60.0, 10.0);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_SCRUB);
    before = view->physics.offset;
    touch_move(716.0f, 330.0f, base + 70.0);
    step(base + 70.0, 0.0);
    EXPECT_TRUE(view->physics.offset != before);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_SCRUB);
    touch_up(716.0f, 330.0f, base + 80.0);
    step(base + 80.0, 0.0);
    EXPECT_TRUE(view->physics.phase != FOCAL_SCROLL_SCRUB);

    begin(utest_result, &config);
    view = scroll_state();
    if (!view) return;
    touch_down(300.0f, 300.0f, base);
    step(base, 0.0);
    hold(base, base + 60.0, 10.0);
    EXPECT_TRUE(view->physics.phase != FOCAL_SCROLL_SCRUB && view->physics.offset == 0.0f);
    touch_up(300.0f, 300.0f, base + 60.0);
    step(base + 60.0, 0.0);
}

/* Edge pans start from the edge zone: a horizontal move begins them from the
 * previous report; vertical travel beyond the corridor fails them, and the
 * scroll pan begins; a short vertical move waits for the lift. */
UTEST(gesture, edge_pan)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    struct Focal_ScrollView *view;
    int began;
    double base = 1000.0;

    config.initial_focus = 0;

    begin(utest_result, &config);
    view = scroll_state();
    if (!view) return;
    touch_down(10.0f, 300.0f, base);
    step(base, 0.0);
    touch_move(25.0f, 300.0f, base + 20.0);
    step(base + 20.0, 0.0);
    EXPECT_TRUE(tally(WHO_EDGE, FOCAL_GESTURE_BEGAN) == 0);
    touch_move(40.0f, 300.0f, base + 40.0);
    step(base + 40.0, 0.0);
    began = nth_index(WHO_EDGE, FOCAL_GESTURE_BEGAN, 0);
    EXPECT_TRUE(began >= 0);
    if (began >= 0)
        EXPECT_TRUE(fabs(entries[began].translation_x - 15.0f) < 0.01f);
    touch_up(40.0f, 300.0f, base + 60.0);
    step(base + 60.0, 0.0);
    EXPECT_TRUE(view->physics.offset == 0.0f && view->physics.phase == FOCAL_SCROLL_REST);

    /* Vertical travel beyond the corridor, upward so the content can move. */
    begin(utest_result, &config);
    view = scroll_state();
    if (!view) return;
    touch_down(10.0f, 390.0f, base);
    step(base, 0.0);
    touch_move(10.0f, 365.0f, base + 20.0);
    step(base + 20.0, 0.0);
    touch_move(10.0f, 300.0f, base + 40.0);
    step(base + 40.0, 0.0);
    EXPECT_TRUE(tally(WHO_EDGE, FOCAL_GESTURE_BEGAN) == 0);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_DRAG);
    EXPECT_TRUE(view->physics.offset < 15.0f);
    touch_up(10.0f, 300.0f, base + 60.0);
    step(base + 60.0, 0.0);

    /* A short vertical move: the scroll pan waits while the edge pan may
     * still begin, and begins on the lift once that pan has failed. */
    begin(utest_result, &config);
    view = scroll_state();
    if (!view) return;
    touch_down(10.0f, 340.0f, base);
    step(base, 0.0);
    touch_move(10.0f, 320.0f, base + 20.0);
    step(base + 20.0, 0.0);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_REST);
    touch_up(10.0f, 320.0f, base + 40.0);
    step(base + 40.0, 0.0);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_FLING);
    hold(base + 40.0, base + 240.0, 20.0);
    EXPECT_TRUE(view->physics.offset > 0.0f);
    EXPECT_TRUE(tally(WHO_EDGE, FOCAL_GESTURE_BEGAN) == 0);
}

/* Both pans pass their thresholds on one report; the relation decides. */
static void horizontal_gesture(int *utest_result, const struct model *config,
                               double base)
{
    begin(utest_result, config);
    touch_down(300.0f, 20.0f, base);
    step(base, 0.0);
    touch_move(330.0f, 20.0f, base + 20.0);
    step(base + 20.0, 0.0);
    touch_up(330.0f, 20.0f, base + 40.0);
    step(base + 40.0, 0.0);
}

UTEST(gesture, pan_can_use_pointer_and_touch_slop)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.custom_slop = 1;
    for (unsigned int pointer = 0; pointer <= 1; ++pointer) {
        begin(utest_result, &config);
        touch_down(300, 20, 1010);
        queue[queued_count - 1].report.pointer = pointer;
        step(1010, 0);
        touch_move(305, 20, 1030);
        step(1030, 0);
        EXPECT_EQ(pointer, tally(WHO_CHILD, FOCAL_GESTURE_BEGAN));
        touch_move(309, 20, 1050);
        step(1050, 0);
        EXPECT_EQ(1u, tally(WHO_CHILD, FOCAL_GESTURE_BEGAN));
        touch_up(309, 20, 1070);
        step(1070, 0);
    }
}

UTEST(gesture, arbitration)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    int refused, begun;

    config.parent_pan = 1;
    config.relation = RELATION_NONE;
    horizontal_gesture(utest_result, &config, 1000.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_BEGAN) == 1);
    EXPECT_TRUE(tally(WHO_PARENT, FOCAL_GESTURE_BEGAN) == 0);

    config.relation = RELATION_SIMULTANEOUS;
    horizontal_gesture(utest_result, &config, 2000.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_BEGAN) == 1 &&
           tally(WHO_PARENT, FOCAL_GESTURE_BEGAN) == 1);

    config.relation = RELATION_REQUIRE_FAILURE;
    config.parent_begins = 0;
    horizontal_gesture(utest_result, &config, 3000.0);
    refused = nth_index(WHO_PARENT, FOCAL_GESTURE_SHOULD_BEGIN, 0);
    begun = nth_index(WHO_CHILD, FOCAL_GESTURE_BEGAN, 0);
    EXPECT_TRUE(refused >= 0 && begun > refused && tally(WHO_CHILD, FOCAL_GESTURE_BEGAN) == 1);
    EXPECT_TRUE(tally(WHO_PARENT, FOCAL_GESTURE_BEGAN) == 0);

    config.parent_begins = 1;
    horizontal_gesture(utest_result, &config, 4000.0);
    EXPECT_TRUE(tally(WHO_PARENT, FOCAL_GESTURE_BEGAN) == 1 &&
           tally(WHO_CHILD, FOCAL_GESTURE_BEGAN) == 0);
}

/* SHOULD_RECEIVE 0 removes the button's recognizer for the whole gesture. */
UTEST(gesture, receive_refused)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    config.button_receives = 0;
    begin(utest_result, &config);
    touch_down(30.0f, 20.0f, 1000.0);
    step(1000.0, 0.0);
    touch_move(60.0f, 20.0f, 1020.0);
    step(1020.0, 0.0);
    touch_up(60.0f, 20.0f, 1040.0);
    step(1040.0, 0.0);
    EXPECT_TRUE(entry_count == 1 && entries[0].who == WHO_BUTTON &&
           entries[0].phase == FOCAL_GESTURE_SHOULD_RECEIVE);
}

/* A second finger cancels a began pan; the first finger's moves are ignored
 * until both lift; a later gesture works. */
UTEST(gesture, second_finger)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    unsigned before;
    double base = 1000.0;
    begin(utest_result, &config);
    touch_down(300.0f, 20.0f, base);
    step(base, 0.0);
    touch_move(330.0f, 20.0f, base + 20.0);
    step(base + 20.0, 0.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_BEGAN) == 1);
    queue_report(1, FOCAL_TOUCH_BEGAN, 500.0f, 20.0f, base + 30.0);
    step(base + 30.0, 0.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_CANCELED) == 1);
    before = entry_count;
    touch_move(360.0f, 20.0f, base + 40.0);
    step(base + 40.0, 0.0);
    touch_move(390.0f, 20.0f, base + 50.0);
    step(base + 50.0, 0.0);
    touch_up(390.0f, 20.0f, base + 60.0);
    step(base + 60.0, 0.0);
    EXPECT_TRUE(entry_count == before);
    queue_report(1, FOCAL_TOUCH_ENDED, 500.0f, 20.0f, base + 70.0);
    step(base + 70.0, 0.0);
    EXPECT_TRUE(!Focal_Touch_down());

    touch_down(300.0f, 20.0f, base + 100.0);
    step(base + 100.0, 0.0);
    touch_move(330.0f, 20.0f, base + 120.0);
    step(base + 120.0, 0.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_BEGAN) == 2);
}

UTEST(gesture, pinch_scales_and_suppresses_tap)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.pinch = 1;
    begin(utest_result, &config);

    /* The first touch may arrive in either slot. */
    queue_report(1, FOCAL_TOUCH_BEGAN, 30.0f, 20.0f, 1010.0);
    step(1010.0, 0.0);
    EXPECT_EQ(1u, tally(WHO_BUTTON, FOCAL_GESTURE_PRESSED));
    EXPECT_EQ(0u, tally(WHO_PINCH, FOCAL_GESTURE_BEGAN));

    touch_down(50.0f, 20.0f, 1020.0);
    step(1020.0, 0.0);
    int began = nth_index(WHO_PINCH, FOCAL_GESTURE_BEGAN, 0);
    ASSERT_TRUE(began >= 0);
    EXPECT_EQ(1.0f, entries[began].scale);
    EXPECT_EQ(CLAY_ID("button").id, entries[began].attached);
    EXPECT_EQ(1u, tally(WHO_BUTTON, FOCAL_GESTURE_UNPRESSED));
    EXPECT_EQ(0u, tally(WHO_PINCH, FOCAL_GESTURE_CHANGED));

    touch_move(70.0f, 20.0f, 1030.0);
    step(1030.0, 0.0);
    int changed = nth_index(WHO_PINCH, FOCAL_GESTURE_CHANGED, 0);
    ASSERT_TRUE(changed >= 0);
    EXPECT_NEAR(2.0f, entries[changed].scale, 0.001f);

    queue_report(1, FOCAL_TOUCH_MOVED, 40.0f, 30.0f, 1040.0);
    step(1040.0, 0.0);
    changed = nth_index(WHO_PINCH, FOCAL_GESTURE_CHANGED, 1);
    ASSERT_TRUE(changed >= 0);
    EXPECT_NEAR(sqrtf(10.0f) / 2.0f, entries[changed].scale, 0.001f);

    touch_up(70.0f, 30.0f, 1050.0);
    step(1050.0, 0.0);
    int ended = nth_index(WHO_PINCH, FOCAL_GESTURE_ENDED, 0);
    ASSERT_TRUE(ended >= 0);
    EXPECT_NEAR(sqrtf(10.0f) / 2.0f, entries[ended].scale, 0.001f);

    queue_report(1, FOCAL_TOUCH_ENDED, 40.0f, 30.0f, 1060.0);
    step(1060.0, 0.0);
    EXPECT_EQ(1u, tally(WHO_PINCH, FOCAL_GESTURE_ENDED));
    EXPECT_EQ(0u, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));

    touch_down(30.0f, 20.0f, 1070.0);
    touch_up(30.0f, 20.0f, 1080.0);
    step(1080.0, 0.0);
    EXPECT_EQ(1u, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));
}

UTEST(gesture, pinch_requires_both_touch_downs_on_attachment)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.pinch = 1;
    begin(utest_result, &config);

    touch_down(30.0f, 20.0f, 1010.0);
    queue_report(1, FOCAL_TOUCH_BEGAN, 300.0f, 20.0f, 1020.0);
    queue_report(1, FOCAL_TOUCH_MOVED, 70.0f, 20.0f, 1030.0);
    touch_up(30.0f, 20.0f, 1040.0);
    queue_report(1, FOCAL_TOUCH_ENDED, 70.0f, 20.0f, 1050.0);
    step(1050.0, 0.0);
    EXPECT_EQ(0u, tally(WHO_PINCH, FOCAL_GESTURE_BEGAN));
    EXPECT_EQ(0u, tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED));
}

UTEST(gesture, pinch_replaces_pan_and_cancels_on_contact_loss)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.pinch = 1;
    begin(utest_result, &config);

    touch_down(300.0f, 20.0f, 1010.0);
    touch_move(330.0f, 20.0f, 1020.0);
    step(1020.0, 0.0);
    EXPECT_EQ(1u, tally(WHO_CHILD, FOCAL_GESTURE_BEGAN));

    queue_report(1, FOCAL_TOUCH_BEGAN, 350.0f, 20.0f, 1030.0);
    queue_report(1, FOCAL_TOUCH_MOVED, 370.0f, 20.0f, 1040.0);
    step(1040.0, 0.0);
    int canceled_pan = nth_index(WHO_CHILD, FOCAL_GESTURE_CANCELED, 0);
    int began_pinch = nth_index(WHO_PINCH, FOCAL_GESTURE_BEGAN, 0);
    EXPECT_TRUE(canceled_pan >= 0 && canceled_pan < began_pinch);
    int changed = nth_index(WHO_PINCH, FOCAL_GESTURE_CHANGED, 0);
    ASSERT_TRUE(changed >= 0);
    EXPECT_NEAR(2.0f, entries[changed].scale, 0.001f);

    queue_report(1, FOCAL_TOUCH_CANCELED, 370.0f, 20.0f, 1050.0);
    touch_up(330.0f, 20.0f, 1060.0);
    step(1060.0, 0.0);
    int canceled_pinch = nth_index(WHO_PINCH, FOCAL_GESTURE_CANCELED, 0);
    ASSERT_TRUE(canceled_pinch >= 0);
    EXPECT_NEAR(2.0f, entries[canceled_pinch].scale, 0.001f);
    EXPECT_EQ(0u, tally(WHO_PINCH, FOCAL_GESTURE_ENDED));
}

/* Lost reports cancel a began pan. */
UTEST(gesture, lost_reports)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    unsigned before;
    double base = 1000.0;
    begin(utest_result, &config);
    touch_down(300.0f, 20.0f, base);
    step(base, 0.0);
    touch_move(330.0f, 20.0f, base + 20.0);
    step(base + 20.0, 0.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_BEGAN) == 1);
    queued_count = 0;
    queue[queued_count++] = (struct queued){.lost = 1};
    step(base + 30.0, 0.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_CANCELED) == 1);
    before = entry_count;
    touch_move(360.0f, 20.0f, base + 40.0);
    step(base + 40.0, 0.0);
    EXPECT_TRUE(entry_count == before);
}

/* A pan that cancels the gesture from its BEGAN action gets CANCELED and no
 * CHANGED after it. */
UTEST(gesture, cancel_in_began)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    int began, canceled;
    double base = 1000.0;
    config.cancel_on_begin = 1;
    begin(utest_result, &config);
    touch_down(300.0f, 20.0f, base);
    step(base, 0.0);
    touch_move(330.0f, 20.0f, base + 20.0);
    step(base + 20.0, 0.0);
    began = nth_index(WHO_CHILD, FOCAL_GESTURE_BEGAN, 0);
    canceled = nth_index(WHO_CHILD, FOCAL_GESTURE_CANCELED, 0);
    EXPECT_TRUE(began >= 0 && canceled > began);
    touch_move(360.0f, 20.0f, base + 40.0);
    step(base + 40.0, 0.0);
    touch_move(400.0f, 20.0f, base + 60.0);
    step(base + 60.0, 0.0);
    EXPECT_TRUE(tally(WHO_CHILD, FOCAL_GESTURE_CHANGED) == 0);
}

/* Once the button is no longer declared, its recognizer is gone. */
UTEST(gesture, lifetime)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    begin(utest_result, &config);
    touch_down(30.0f, 20.0f, 1000.0);
    step(1000.0, 0.0);
    touch_up(33.0f, 20.0f, 1050.0);
    step(1050.0, 0.0);
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED) == 1);

    config.show_button = 0;
    change(&config);
    step(1100.0, 0.0);
    entry_count = 0;
    touch_down(30.0f, 20.0f, 1200.0);
    step(1200.0, 0.0);
    touch_up(33.0f, 20.0f, 1250.0);
    step(1250.0, 0.0);
    /* The pad covers the title where the button was: its child may be
     * touched, but the button's recognizer gets no calls. */
    EXPECT_TRUE(tally(WHO_BUTTON, FOCAL_GESTURE_SHOULD_RECEIVE) == 0 &&
           tally(WHO_BUTTON, FOCAL_GESTURE_RECOGNIZED) == 0);
}

/* Release velocity blends the last two instantaneous velocities; a finger
 * still for release_still_ms releases at rest. */
UTEST(gesture, velocity)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    int began, changed, ended;
    double base = 1000.0;
    config.child_axis = AXIS_VERTICAL;
    begin(utest_result, &config);
    touch_down(300.0f, 5.0f, base);
    step(base, 0.0);
    touch_move(300.0f, 25.0f, base + 20.0);
    step(base + 20.0, 0.0);
    touch_move(300.0f, 65.0f, base + 40.0);
    step(base + 40.0, 0.0);
    began = index_at(WHO_CHILD, FOCAL_GESTURE_BEGAN, base + 20.0);
    EXPECT_TRUE(began >= 0 && fabs(entries[began].velocity_y - 1000.0f) < 0.5f);
    changed = index_at(WHO_CHILD, FOCAL_GESTURE_CHANGED, base + 40.0);
    EXPECT_TRUE(changed >= 0 && fabs(entries[changed].velocity_y - 1200.0f) < 0.5f);
    touch_up(300.0f, 65.0f, base + 100.0);
    step(base + 100.0, 0.0);
    ended = nth_index(WHO_CHILD, FOCAL_GESTURE_ENDED, 0);
    EXPECT_TRUE(ended >= 0 && entries[ended].velocity_y == 0.0f);

    entry_count = 0;
    touch_down(300.0f, 5.0f, base + 500.0);
    step(base + 500.0, 0.0);
    touch_move(300.0f, 25.0f, base + 520.0);
    step(base + 520.0, 0.0);
    touch_move(300.0f, 65.0f, base + 540.0);
    step(base + 540.0, 0.0);
    touch_up(300.0f, 65.0f, base + 550.0);
    step(base + 550.0, 0.0);
    ended = nth_index(WHO_CHILD, FOCAL_GESTURE_ENDED, 0);
    EXPECT_TRUE(ended >= 0 && fabs(entries[ended].velocity_y - 1200.0f) < 0.5f);
}

/* A pan extrapolates the last two timed reports to the frame's
 * presentation, by at most prediction_ms. */
UTEST(gesture, prediction)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    int changed;
    double base = 1000.0;
    config.child_axis = AXIS_VERTICAL;
    begin(utest_result, &config);
    touch_down(300.0f, 5.0f, base);
    step(base, 0.0);
    touch_move(300.0f, 25.0f, base + 20.0);
    step(base + 20.0, 0.0);
    touch_move(300.0f, 65.0f, base + 40.0);
    step(base + 40.0, base + 56.0);
    changed = index_at(WHO_CHILD, FOCAL_GESTURE_CHANGED, base + 40.0);
    EXPECT_TRUE(changed >= 0 && fabs((entries[changed].presented_y - entries[changed].translation_y) -
                                32.0f) < 0.5f);
    step(base + 60.0, base + 100.0);
    changed = index_at(WHO_CHILD, FOCAL_GESTURE_CHANGED, base + 60.0);
    EXPECT_TRUE(changed >= 0 && fabs((entries[changed].presented_y - entries[changed].translation_y) -
                                40.0f) < 0.5f);
    touch_up(300.0f, 65.0f, base + 70.0);
    step(base + 70.0, 0.0);
}

/* A horizontal pan ending far or fast enough is a swipe in its direction. */
UTEST(gesture, swipe)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    int ended;
    double base = 1000.0;
    begin(utest_result, &config);
    touch_down(300.0f, 20.0f, base);
    step(base, 0.0);
    touch_move(400.0f, 20.0f, base + 200.0);
    step(base + 200.0, 0.0);
    touch_up(400.0f, 20.0f, base + 210.0);
    step(base + 210.0, 0.0);
    ended = nth_index(WHO_CHILD, FOCAL_GESTURE_ENDED, 0);
    EXPECT_TRUE(ended >= 0 && entries[ended].swipe == 1 + FOCAL_RIGHT);

    touch_down(300.0f, 20.0f, base + 500.0);
    step(base + 500.0, 0.0);
    touch_move(350.0f, 20.0f, base + 700.0);
    step(base + 700.0, 0.0);
    touch_up(350.0f, 20.0f, base + 710.0);
    step(base + 710.0, 0.0);
    ended = nth_index(WHO_CHILD, FOCAL_GESTURE_ENDED, 1);
    EXPECT_TRUE(ended >= 0 && entries[ended].swipe == 0);

    touch_down(300.0f, 20.0f, base + 1000.0);
    step(base + 1000.0, 0.0);
    touch_move(330.0f, 20.0f, base + 1030.0);
    step(base + 1030.0, 0.0);
    touch_up(330.0f, 20.0f, base + 1040.0);
    step(base + 1040.0, 0.0);
    ended = nth_index(WHO_CHILD, FOCAL_GESTURE_ENDED, 2);
    EXPECT_TRUE(ended >= 0 && entries[ended].swipe == 1 + FOCAL_RIGHT);
}

/* An element fixed in a scroll view, over its content, is in the scroll
 * view's hit chain: a drag on it scrolls the content, not the element. */
UTEST(gesture, fixed_child)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    struct Focal_ScrollView *view;
    float before;
    double base = 1000.0;
    config.show_float = 1;
    begin(utest_result, &config);
    view = scroll_state();
    if (!view) return;
    before = view->physics.offset;
    touch_down(350.0f, 250.0f, base);
    step(base, 0.0);
    EXPECT_TRUE(Focal_Gesture_hitElement(ui) == CLAY_ID("float").id);
    touch_move(350.0f, 230.0f, base + 20.0);
    step(base + 20.0, 0.0);
    touch_move(350.0f, 210.0f, base + 40.0);
    step(base + 40.0, 0.0);
    touch_up(350.0f, 210.0f, base + 50.0);
    step(base + 50.0, 0.0);
    /* The drag's first pan-threshold distance is the physics' touch slop, so
     * 40 px of travel scrolls 22.33 px. */
    EXPECT_TRUE(view->physics.offset > before + 20.0f);
    touch_down(350.0f, 250.0f, base + 1000.0);
    step(base + 1000.0, 0.0);
    EXPECT_TRUE(Focal_Gesture_hitElement(ui) == CLAY_ID("float").id);
    touch_up(350.0f, 250.0f, base + 1010.0);
    step(base + 1010.0, 0.0);
}

/* A root-floating child is reparented outside the viewport, so its hit chain
 * excludes the scroll recognizer and its drag leaves content stationary. */
UTEST(gesture, root_floating_child_escapes_scroll_view)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    struct Focal_ScrollView *view;
    float before;
    double base = 1000.0;
    config.show_float = 1;
    config.float_at_root = 1;
    begin(utest_result, &config);
    view = scroll_state();
    if (!view) return;
    before = view->physics.offset;
    touch_down(350.0f, 250.0f, base);
    step(base, 0.0);
    EXPECT_TRUE(Focal_Gesture_hitElement(ui) == CLAY_ID("float").id);
    touch_move(350.0f, 230.0f, base + 20.0);
    step(base + 20.0, 0.0);
    touch_move(350.0f, 210.0f, base + 40.0);
    step(base + 40.0, 0.0);
    touch_up(350.0f, 210.0f, base + 50.0);
    step(base + 50.0, 0.0);
    EXPECT_EQ(before, view->physics.offset);
}

/* Drag from x0 to x1 along the title row in 16 ms reports, hold still past
 * release_still_ms (a release at rest between two values), lift and let the
 * motion settle. Returns the time after settling. */
static double strip_drag(float x0, float x1, float y1, double base)
{
    int i;
    touch_down(x0, 20.0f, base);
    step(base, 0.0);
    for (i = 1; i <= 10; ++i) {
        touch_move(x0 + (x1 - x0) * (float)i / 10.0f, 20.0f + (y1 - 20.0f) * (float)i / 10.0f,
                   base + 16.0 * i);
        step(base + 16.0 * i, 0.0);
    }
    hold(base + 160.0, base + 240.0, 16.0);
    touch_up(x1, y1, base + 240.0);
    step(base + 240.0, 0.0);
    hold(base + 240.0, base + 2240.0, 16.0);
    return base + 2240.0;
}

/* The strip's offset as drawn: its content's bounds origin, which the draw
 * moves while the strip glides. */
static float strip_offset(void)
{
    const struct Focal_ScrollView *strip = strip_state();
    uint16_t content;
    if (!strip) return -1.0f;
    content = Focal_Layer_find(&tree, strip->content_id);
    return content == FOCAL_LAYER_NONE ? -1.0f : tree.layers[content].model.bounds_origin_x;
}

UTEST(gesture, picker_buttons_and_dials_center_once_per_input)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.show_button = 0;
    config.strip = 1;
    for (int glide = 0; glide <= 1; ++glide) {
        config.strip_settles = glide;
        begin(utest_result, &config);
        struct Focal_Event move = {
            .kind = FOCAL_MOVE, .direction = FOCAL_RIGHT, .time_ms = 1010};
        struct Focal_Event turn = {
            .kind = FOCAL_ADJUST, .amount = 2, .time_ms = 1020};
        ASSERT_TRUE(Focal_dispatch(ui, &move));
        EXPECT_EQ(1, model.strip_focus);
        ASSERT_TRUE(Focal_dispatch(ui, &turn));
        EXPECT_EQ(3, model.strip_focus);
        EXPECT_EQ(FOCAL_SCROLL_FOCUS, strip_state()->physics.phase);
        hold(1040.0, 1400.0, 16.0);
        EXPECT_NEAR(3.0f * STRIP, strip_offset(), 0.5f);
        EXPECT_EQ(FOCAL_SCROLL_REST, strip_state()->physics.phase);
        EXPECT_EQ(3, model.strip_focus);
        EXPECT_EQ(2u, model.strip_focus_calls);
    }
}

UTEST(gesture, picker_scroll_moves_without_intermediate_choice_callbacks)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.show_button = 0;
    config.strip = 1;
    config.strip_settles = 1;
    begin(utest_result, &config);

    config.strip_initial = 3;
    ++config.strip_serial;
    change(&config);
    step(1050.0, 0.0);
    step(1100.0, 0.0);
    /* Two values past the viewport: the last of them scrolls in. */
    EXPECT_TRUE(strip_offset() > 2.0f * STRIP && strip_offset() < 3.0f * STRIP);
    EXPECT_EQ(1u, model.strip_focus_calls);
    EXPECT_EQ(3, model.strip_focus);

    hold(1100.0, 1250.0, 50.0);
    EXPECT_NEAR(3.0f * STRIP, strip_offset(), 0.5f);
    EXPECT_EQ(1u, model.strip_focus_calls);
}

UTEST(gesture, picker_pan_chooses_once_after_the_drag)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.show_button = 0;
    config.strip = 1;
    config.strip_settles = 1;
    begin(utest_result, &config);

    touch_down(150.0f, 20.0f, 1100.0);
    step(1100.0, 0.0);
    const float end = 150.0f - 0.8f * STRIP;
    for (int i = 1; i <= 10; ++i) {
        const double at = 1100.0 + 16.0 * i;
        touch_move(150.0f + (end - 150.0f) * (float)i / 10.0f, 20.0f, at);
        step(at, 0.0);
    }
    EXPECT_EQ(0u, model.strip_focus_calls);
    hold(1260.0, 1340.0, 16.0);
    touch_up(end, 20.0f, 1340.0);
    step(1340.0, 0.0);
    hold(1340.0, 1840.0, 16.0);
    EXPECT_NEAR((float)STRIP, strip_offset(), 0.5f);
    EXPECT_EQ(1u, model.strip_focus_calls);
    EXPECT_EQ(1, model.strip_focus);
}

/* A value wider or narrower than the last one resizes the strip and its rows
 * under the offset, and can bounce it back inside the content. The row then at
 * the center is not the user's choice: only a pan chooses. */
UTEST(gesture, strip_resize_does_not_choose_a_value)
{
    static const float widths[] = {0.7f, 1.12f, 1.4f, 1.8f};
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.show_button = 0;
    config.strip = 1;
    for (int glide = 0; glide <= 1; ++glide)
        for (unsigned i = 0; i < sizeof widths / sizeof *widths; ++i) {
            config.strip_settles = glide;
            config.strip_width = 0.0f;
            begin(utest_result, &config);
            struct Focal_Event turn = {.kind = FOCAL_ADJUST, .amount = 8, .time_ms = 1010};
            ASSERT_TRUE(Focal_dispatch(ui, &turn));
            step(1020.0, 0.0);
            ASSERT_EQ(8, model.strip_focus);
            model.strip_focus_calls = 0;

            struct model resized = config;
            resized.strip_width = widths[i] * STRIP;
            change(&resized);
            model.strip_focus = -1;
            model.strip_focus_calls = 0;
            hold(1040.0, 4000.0, 16.0);
            EXPECT_EQ(0u, model.strip_focus_calls);
            EXPECT_NEAR(8.0f * widths[i] * STRIP, strip_offset(), 0.75f);

            /* The user's own pan still chooses at the new width. */
            strip_drag(100.0f, 100.0f + 0.8f * resized.strip_width, 20.0f, 4100.0);
            EXPECT_EQ(7, model.strip_focus);
            EXPECT_NEAR(7.0f * widths[i] * STRIP, strip_offset(), 0.75f);
        }
}

UTEST(gesture, picker_layout_offset_does_not_choose_a_value)
{
    ASSERT_TRUE(setup());
    struct model config = defaults;
    config.show_button = 0;
    config.strip = 1;
    config.strip_settles = 1;
    begin(utest_result, &config);

    config.strip_layout_offset = STRIP;
    change(&config);
    step(1050.0, 0.0);
    hold(1050.0, 1300.0, 50.0);
    EXPECT_EQ(0u, model.strip_focus_calls);
    EXPECT_NEAR(0.0f, strip_offset(), 0.5f);
}

/* A horizontal strip with centered focus (a Q tile's values) snaps a release
 * between two values to the nearer one, in either direction, through the
 * picker wheel's centering. A vertical drag leaves it; a pan attached
 * elsewhere drives it with Focal_ScrollView_follow. */
UTEST(gesture, strip_snap)
{
    ASSERT_TRUE(setup());

    struct model config = defaults;
    double t = 1000.0;
    struct Focal_LazyList *values;
    config.show_button = 0;
    config.child_axis = 0;
    config.strip = 1;
    config.strip_initial = 3;
    begin(utest_result, &config);
    hold(1000.0, 1100.0, 16.0);
    EXPECT_TRUE(fabsf(strip_offset() - 3.0f * STRIP) < 0.5f && model.strip_focus_calls == 0);
    /* Back to the first value for the drags below. */
    config.strip_initial = 0;
    config.strip = 0;
    change(&config);
    step(1150.0, 0.0);
    config.strip = 1;
    change(&config);
    step(1200.0, 0.0);
    t = 1200.0;
    EXPECT_TRUE(strip_state() && strip_state()->viewport_length == STRIP &&
           strip_state()->content_length == STRIP * STRIP_VALUES);

    /* 0.6 of a value to the left: the next value. */
    t = strip_drag(150.0f, 150.0f - 0.6f * STRIP, 20.0f, t);
    {
        uint16_t index = Focal_Layer_find(&tree, CLAY_ID("strip_values").id);
        values = index == FOCAL_LAYER_NONE ? 0 : owners[index].state;
    }
    EXPECT_TRUE(fabsf(strip_offset() - STRIP) < 0.5f && strip_state()->physics.phase == FOCAL_SCROLL_REST);
    EXPECT_TRUE(values && values->focused == 1 && model.strip_focus == 1);

    /* 0.4 of a value further: back to the same value. */
    t = strip_drag(150.0f, 150.0f - 0.4f * STRIP, 20.0f, t + 500.0);
    EXPECT_TRUE(fabsf(strip_offset() - STRIP) < 0.5f && model.strip_focus == 1);

    /* 0.6 of a value to the right: the previous value. */
    t = strip_drag(50.0f, 50.0f + 0.6f * STRIP, 20.0f, t + 500.0);
    EXPECT_TRUE(fabsf(strip_offset()) < 0.5f && model.strip_focus == 0);

    /* A vertical drag on the strip does not scroll it. */
    model.strip_focus_calls = 0;
    t = strip_drag(100.0f, 110.0f, 300.0f, t + 500.0);
    EXPECT_TRUE(fabsf(strip_offset()) < 0.5f && model.strip_focus_calls == 0);

    /* The pad's pan drives the strip and snaps the same way. */
    config.parent_pan = 1;
    config.follow = 1;
    change(&config);
    step(t + 500.0, 0.0);
    t = strip_drag(500.0f, 500.0f - 1.7f * STRIP, 20.0f, t + 520.0);
    EXPECT_TRUE(fabsf(strip_offset() - 2.0f * STRIP) < 0.5f && model.strip_focus == 2);
}

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    uint16_t root;

    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, WIDTH, HEIGHT);
    if (!make_ui()) return 0;
    if (Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks) != 0)
        return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    return 1;
}

UTEST_MAIN()

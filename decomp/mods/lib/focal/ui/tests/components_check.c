/* Component checks: a navigation stack of list pages with a tab rail, an
 * option presentation and focus groups, driven through frames, keys and
 * touch frames. Glyphs are layer-layout's test stand-ins. */
#include "focal_control.h"
#include "x70_glyphs.h"
#include "focal_focus.h"
#include "focal_lazy_list.h"
#include "focal_navigation.h"
#include "focal_presentation.h"
#include "focal_scroll_view.h"
#include "focal_transition_sample.h"
#include "animation_host.h"
#include "../ui_internal.h"
#include "utest.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 720.0f
#define HEIGHT 480.0f
#define ROW 40.0f
#define ROWS 40u
#define OPTIONS 10u
#define RAIL 80.0f
#define LAYERS 192
#define ITEMS 16384
#define TEXT_BYTES 16384
#define ELEMENTS 512
#define MAX_DEPTH 8
#define CLOCK_PER_MS 3000.0
#define TOUCH_CAPACITY 64u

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
static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }
static int make_ui(void)
{
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    ui = Focal_create(ui_storage, Focal_storageSize());
    return ui != 0;
}
static struct x70_glyphs glyph_cache;
static volatile uint32_t undimmed_drawers;
static void *clay_memory;

static int setup(void);
static double now;

struct query_call {
    int operation, result;
    uint32_t id;
    float offset;
    int immediate;
    uint32_t time;
    struct Focal_LazyRows *rows;
    struct Focal_ScrollMetrics *metrics;
    Clay_BoundingBox *bounds;
};

static void query_scoped(void *context)
{
    struct query_call *call = context;
    switch (call->operation) {
    case 0: call->result = Focal_LazyList_rows(call->id, call->rows); break;
    case 1: call->result = Focal_ScrollView_metrics(call->id, call->metrics); break;
    case 2: call->result = Focal_ScrollView_scrollToID(call->id, call->offset, call->immediate, call->time); break;
    case 3: call->result = Focal_Presentation_panelBounds(call->id, call->bounds); break;
    case 4: Focal_LazyList_trim(call->id); break;
    case 5: Focal_Control_takeFocus(call->id); break;
    }
}
static int query_rows(uint32_t id, struct Focal_LazyRows *rows)
{
    struct query_call call = {.operation = 0, .id = id, .rows = rows};
    Focal_step(ui, query_scoped, &call); return call.result;
}
static int query_metrics(uint32_t id, struct Focal_ScrollMetrics *metrics)
{
    struct query_call call = {.operation = 1, .id = id, .metrics = metrics};
    Focal_step(ui, query_scoped, &call); return call.result;
}
static int query_scroll_to(uint32_t id, float offset, int immediate, uint32_t time)
{
    struct query_call call = {.operation = 2, .id = id, .offset = offset,
                              .immediate = immediate, .time = time};
    Focal_step(ui, query_scoped, &call); return call.result;
}
static int query_panel_bounds(uint32_t id, Clay_BoundingBox *bounds)
{
    struct query_call call = {.operation = 3, .id = id, .bounds = bounds};
    Focal_step(ui, query_scoped, &call); return call.result;
}
static void query_trim(uint32_t id)
{
    struct query_call call = {.operation = 4, .id = id};
    Focal_step(ui, query_scoped, &call);
}
static void focus_control_test(uint32_t id)
{
    struct query_call call = {.operation = 5, .id = id};
    Focal_step(ui, query_scoped, &call);
}

/* ---- The app ----------------------------------------------------------- */

struct app {
    uint32_t revision;
    uint32_t depth, key;          /* the stack as declared; depth 1..MAX_DEPTH */
    uint8_t show_navigation;      /* 0: the root declares nothing (unmount) */
    uint8_t presented;            /* the option popup */
    uint8_t fades;                /* it fades the first page's rows out */
    uint32_t nav_id, popup_id;
    uint8_t show_probe;           /* the cleanup probe component */
    int back_calls, dismiss_calls, dismissed_calls, probe_cleanups;
    int tab_focus_reports;
    uint32_t rail_member;         /* last rail on_focus member (0: left) */
    uint32_t rows_member;         /* last rows-group on_focus member */
    int selected_tab;             /* rail on_select, -1 none */
    uint16_t retained_layers;     /* navigation style budget, 0 none */
    struct Focal_LazyList *rows[MAX_DEPTH + 1]; /* by depth, as last declared */
    struct Focal_LazyList *options;
    /* A control page on top of the stack instead of a list page. */
    uint8_t control, replace_on_accept;
    uint8_t drawer; /* a custom drawer's item on the first page */
    int moved, stepped, dial_stepped, accepts, cancels;
    uint32_t tapped;
};
static struct app app;

enum navigation_query_operation {
    NAVIGATION_PAGE, NAVIGATION_SCRIM, NAVIGATION_SHADOW, NAVIGATION_DEPTH,
    NAVIGATION_CONTAINER, NAVIGATION_PHASE, NAVIGATION_LEAVING,
    NAVIGATION_RETAINED, NAVIGATION_RETAINED_LAYERS, NAVIGATION_POPPING,
};
struct navigation_query {
    uint32_t id, slot, value;
    int operation, popping;
    enum Focal_NavigationPhase phase;
};
static void navigation_query_scoped(void *context)
{
    struct navigation_query *call = context;
    switch (call->operation) {
    case NAVIGATION_PAGE: call->value = Focal_Navigation_pageID(call->id); break;
    case NAVIGATION_SCRIM: call->value = Focal_Navigation_scrimID(call->id); break;
    case NAVIGATION_SHADOW: call->value = Focal_Navigation_shadowID(call->id); break;
    case NAVIGATION_DEPTH: call->value = Focal_Navigation_depth(call->id); break;
    case NAVIGATION_CONTAINER: call->value = Focal_Navigation_containerID(call->id); break;
    case NAVIGATION_PHASE: call->phase = Focal_Navigation_phase(call->id); break;
    case NAVIGATION_LEAVING: call->value = Focal_Navigation_leavingID(call->id); break;
    case NAVIGATION_RETAINED: call->value = Focal_Navigation_retainedID(call->id, call->slot); break;
    case NAVIGATION_RETAINED_LAYERS:
        call->value = Focal_Navigation_retainedLayers(call->id, call->slot); break;
    case NAVIGATION_POPPING: call->popping = Focal_Navigation_popping(call->id); break;
    }
}
static struct navigation_query navigation_query(int operation, uint32_t slot)
{
    struct navigation_query call = {.id = app.nav_id, .slot = slot, .operation = operation};
    Focal_step(ui, navigation_query_scoped, &call);
    return call;
}
static uint32_t navigation_value(int operation, uint32_t slot)
{
    return navigation_query(operation, slot).value;
}
static enum Focal_NavigationPhase navigation_phase(void)
{
    return navigation_query(NAVIGATION_PHASE, 0).phase;
}
static int navigation_popping(void)
{
    return navigation_query(NAVIGATION_POPPING, 0).popping;
}

static const struct Focal_LayerShadow shadow = {{0, 0, 0, 128}, 8, 2, 0};

static struct Focal_ScrollViewStyle scroll_style = {
    5.0f, 3.0f, 36.0f, {255, 255, 255, 128}};

static void on_back(void *c)
{
    (void)c;
    ++app.back_calls;
    if (app.depth > 1) --app.depth;
    ++app.revision;
}

static void on_dismiss(void *c)
{
    (void)c;
    ++app.dismiss_calls;
    app.presented = 0;
    ++app.revision;
}

static void on_dismissed(void *c)
{
    (void)c;
    ++app.dismissed_calls;
}

static void rail_focus(void *c, uint32_t member)
{
    (void)c;
    ++app.tab_focus_reports;
    app.rail_member = member;
}

static void rail_select(void *c, uint32_t member)
{
    uint32_t i;
    (void)c;
    for (i = 0; i < 3; ++i)
        if (CLAY_IDI("tab", i).id == member) app.selected_tab = (int)i;
}

static void rows_focus(void *c, uint32_t member)
{
    (void)c;
    app.rows_member = member;
}

static void control_move(void *c, int delta)
{
    (void)c;
    app.moved += delta;
}

static void control_step(void *c, int steps, uint8_t dial)
{
    (void)c;
    if (dial) app.dial_stepped += steps;
    else app.stepped += steps;
}

/* Leaving the control page: one level up, focus back to what it covered. */
static void control_leave(void)
{
    app.control = 0;
    --app.depth;
    ++app.revision;
    Focal_Control_returnFocus(CLAY_ID("control").id);
}

static void control_accept(void *c)
{
    (void)c;
    ++app.accepts;
    if (app.replace_on_accept) {
        /* The next field page replaces this one. */
        app.replace_on_accept = 0;
        ++app.key;
        ++app.revision;
        return;
    }
    control_leave();
}

static void control_cancel(void *c)
{
    (void)c;
    ++app.cancels;
    control_leave();
}

static void control_tap(void *c, uint32_t element)
{
    (void)c;
    app.tapped = element;
}

static void probe_cleanup(void *state)
{
    (void)state;
    ++app.probe_cleanups;
}

struct probe_state { uint8_t registered; };
static void declare_probe(void)
{
    FOCAL_COMPONENT(Probe) {
        struct probe_state *record = FOCAL_STATE(struct probe_state);
        if (record && !record->registered) {
            record->registered = 1;
            Focal_onCleanup(record, probe_cleanup);
        }
    }
}

/* ---- Components -------------------------------------------------------- */

static void row(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {16, 16, 12, 12}},
        .interactive = true}) {
        CLAY_TEXT(CLAY_STRING("Row"), CLAY_TEXT_CONFIG({.fontSize = 10,
            .textColor = {255, 255, 255, 255}}));
    }
}

static void option(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("option"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {16, 16, 12, 12}},
        .interactive = true}) {
        CLAY_TEXT(CLAY_STRING("Option"), CLAY_TEXT_CONFIG({.fontSize = 10,
            .textColor = {255, 255, 255, 255}}));
    }
}

static void option_focus_bar(const void *props)
{
    const struct Focal_LazyDecoration *d = props;
    CLAY(CLAY_ID("bar"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = {0, 90, 200, d->focused ? 255 : 96}}) {}
}

static float row_height(const void *c, uint32_t i)
{
    (void)c;
    (void)i;
    return ROW;
}

static void popup_body(const void *context)
{
    struct app *state = (struct app *)context;
    FOCAL_SCROLL_VIEW(CLAY_ID("options-scroll"), &scroll_style,
                       .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
        state->options = Focal_LazyList(CLAY_ID("options"),
            &(struct Focal_LazyListProps){.count = OPTIONS, .row_length = row_height,
                .row = option, .focus_decoration = option_focus_bar, .context = state,
                .wraps = 1, .center_opening = 1, .focus = {.index = 6}});
    }
}

static const struct Focal_PresentationStyle popup_style = {
    .push = {0.4f, 1.0f, 0.0f},
    .scrim_color = {0, 0, 0, 255},
    .shadow = &shadow,
    .duration_ms = 180,
    .z = 38,
};

static const struct Focal_PresentationStyle fading_popup_style = {
    .push = {0.4f, 1.0f, 0.0f},
    .scrim_color = {0, 0, 0, 255},
    .shadow = &shadow,
    .duration_ms = 420,
    .z = 38,
    .underneath_fade = {220, 140, 320},
};

static void page(uint32_t depth)
{
    struct Focal_FocusGroupProps rail_props = {0};
    struct Focal_FocusGroupProps rows_props = {0};
    app.popup_id = FOCAL_ID("popup").id;

    FOCAL_PRESENTATION("popup", app.fades ? &fading_popup_style : &popup_style,
        .underneath_id = app.fades ? CLAY_IDI("rows", 1).id : 0,
        .presented = app.presented,
        .attach = {CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP},
        .panel_offset = {400, 100},
        .panel_size = {320, 200},
        .anchor_offset = {376, 190},
        .anchor_size = {24, 24},
        .panel_background = {40, 40, 40, 255},
        .closed_offset = 344,
        .focus_id = CLAY_ID("options").id,
        .dismiss_direction = FOCAL_LEFT,
        .on_dismiss = on_dismiss,
        .on_dismissed = on_dismissed,
        .context = &app) {
        popup_body(&app);
    }
    uint32_t i;

    rail_props.neighbors[FOCAL_RIGHT] = CLAY_IDI("rows-group", 1).id;
    rail_props.wraps = 1;
    rail_props.on_focus = rail_focus;
    rail_props.on_select = rail_select;
    rail_props.context = &app;
    rows_props.preferred = CLAY_IDI("rows", depth).id;
    rows_props.neighbors[FOCAL_LEFT] = depth == 1 ? CLAY_ID("rail").id : 0;
    rows_props.on_focus = rows_focus;
    rows_props.context = &app;

    CLAY(CLAY_IDI("page-body", depth), {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                             CLAY_SIZING_GROW(0)},
                                                    .layoutDirection = CLAY_LEFT_TO_RIGHT}}) {
        if (depth == 1) {
            if (app.drawer)
                CLAY(CLAY_ID("drawn"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
                    .custom = {.customData = Focal_LayerLayout_custom(app.drawer, 0, 0)}}) {}
            FOCAL_FOCUS_GROUP(CLAY_ID("rail"), &rail_props,
                               .sizing = {CLAY_SIZING_FIXED(RAIL), CLAY_SIZING_GROW(0)},
                               .layoutDirection = CLAY_TOP_TO_BOTTOM) {
                for (i = 0; i < 3; ++i) {
                    CLAY(CLAY_IDI("tab", i), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(ROW)}},
                        .focusable = true,
                        .interactive = true}) {}
                }
            }
        }
        FOCAL_FOCUS_GROUP(CLAY_IDI("rows-group", depth), &rows_props,
                           .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
            FOCAL_SCROLL_VIEW(CLAY_IDI("scroll", depth), &scroll_style,
                               .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                app.rows[depth] = Focal_LazyList(CLAY_IDI("rows", depth),
                    &(struct Focal_LazyListProps){
                        .count = ROWS, .row_length = row_height, .row = row,
                        .focus_decoration = option_focus_bar,
                        .context = &app, .focus_margin = ROW, .wraps = 1});
            }
        }
    }

    Focal_Control_prepare(CLAY_ID("control").id);
}

static void control_page(void)
{
    const struct Focal_ControlProps props = {
        .on_move = control_move, .on_step = control_step, .on_accept = control_accept,
        .on_cancel = control_cancel, .on_tap = control_tap, .context = &app, .dial_steps = -1,
    };
    FOCAL_CONTROL(CLAY_ID("control"), &props,
                   .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
        CLAY(CLAY_ID("field"), {.layout = {.sizing = {CLAY_SIZING_FIXED(100),
                                                      CLAY_SIZING_FIXED(60)}},
                                .interactive = true}) {}
    }
}

static void screen(const void *props)
{
    struct Focal_NavigationStyle nav_style = {
        .push = {0.3f, 1.0f, 0.0f},
        .shadow = &shadow,
        .page_background = {0, 0, 0, 255},
        .retained_layers = app.retained_layers,
    };
    (void)props;
    if (app.show_probe) {
        declare_probe();
    }
    if (app.show_navigation) {
        app.nav_id = FOCAL_ID("nav").id;
        FOCAL_NAVIGATION("nav", &nav_style,
                         .depth = app.depth, .page_key = app.key,
                         .on_back = on_back, .context = &app) {
            if (app.control) control_page();
            else page(app.depth);
        }
    }
}

/* ---- Helpers ----------------------------------------------------------- */

/* Lay out, then draw as the runtime does: the animation table moves the
 * layers this check reads. */
static int frame(void)
{
    const int drawn = Focal_frame(ui, screen, &app, app.revision, now);
    return Focal_animationHostDraw(ui, &tree, now) || drawn;
}

/* The renderer's part of one frame: draw the captured pass and scan it
 * out. The toolkit applies the acknowledgment at its next capture. */
static void present_pass(struct Focal_UI *toolkit, uint32_t ms)
{
    const struct Focal_FramePass *pass = Focal_captureFrame(toolkit);
    Focal_frameDrawn(toolkit, pass->sequence);
    Focal_framePresented(toolkit, ms);
    (void)Focal_captureFrame(toolkit);
}

static void present(void)
{
    if (Focal_Presentation_waiting(ui)) present_pass(ui, now);
}

/* Frames 16 ms apart, presenting each, until nothing moves; the number of
 * frames run. */
static int settle(void)
{
    int frames = 0;
    int drawn;
    do {
        now += 16;
        ++frames;
        drawn = frame();
        present();
    } while ((drawn || Focal_pending(ui) || Focal_presentationAwaited(ui)) && frames < 600);
    if (Focal_error(ui)) fprintf(stderr, "DEBUG settle error %s\n", Focal_errorName(ui));
    return frames;
}

static int key(uint8_t kind, uint8_t direction)
{
    struct Focal_Event event;
    memset(&event, 0, sizeof event);
    event.kind = kind;
    event.direction = direction;
    event.time_ms = now;
    return Focal_dispatch(ui, &event);
}

/* Touch reports queued for the next touch frame. */
static struct Focal_TouchReport touch_reports[TOUCH_CAPACITY];
static unsigned int touch_count, touch_next;

static int touch_read(void *context, struct Focal_TouchReport *out)
{
    (void)context;
    if (touch_next == touch_count) return 0;
    *out = touch_reports[touch_next++];
    return 1;
}

static struct Focal_TouchInput touch_input = {touch_read, 0};

static const struct Focal_GestureParams gesture_params = {
    .clock_per_ms = 3000.0f,
    .pan_threshold = 10.0f,
    .tap_movement = 10.0f,
    .tap_max_ms = 500.0f,
    .long_press_ms = 500.0f,
    .long_press_slop = 10.0f,
    .content_touch_delay_ms = 150.0f,
    .velocity_previous_weight = 0.8f,
    .velocity_limit = 10000.0f,
    .release_still_ms = 50.0f,
    .prediction_ms = 0.0f,
    .edge_width = 35.0f,
    .edge_threshold = 10.0f,
    .edge_corridor = 40.0f,
    .edge_corridor_floor = 20.0f,
    .edge_corridor_ms = 300.0f,
    .swipe_fraction = 0.25f,
    .swipe_velocity = 500.0f,
};

static void touch(int *utest_result, uint8_t phase, float x, float y)
{
    struct Focal_TouchReport *report;
    EXPECT_TRUE(touch_count < TOUCH_CAPACITY);
    if (touch_count >= TOUCH_CAPACITY) return;
    report = &touch_reports[touch_count++];
    report->time = (uint32_t)(now * CLOCK_PER_MS);
    report->time_ms = now;
    report->x = x;
    report->y = y;
    report->finger = 0;
    report->phase = phase;
    report->timed = 1;
}

/* Dispatches the queued reports as one touch frame, then empties the queue. */
static void touch_frame(void)
{
    struct Focal_TouchFrame input;
    struct Focal_Event event;
    memset(&input, 0, sizeof input);
    input.input = &touch_input;
    input.params = &gesture_params;
    input.now = (uint32_t)(now * CLOCK_PER_MS);
    input.now_ms = now;
    input.presentation = 0;
    memset(&event, 0, sizeof event);
    event.kind = FOCAL_TOUCHES;
    event.time_ms = now;
    event.touches = &input;
    (void)Focal_dispatch(ui, &event);
    touch_count = touch_next = 0;
}

static void swipe(int *utest_result, float x0, float x1, float y, int steps, double step_ms)
{
    int i;
    touch(utest_result, FOCAL_TOUCH_BEGAN, x0, y);
    touch_frame();
    for (i = 1; i <= steps; ++i) {
        now += step_ms;
        touch(utest_result, FOCAL_TOUCH_MOVED, x0 + (x1 - x0) * (float)i / (float)steps, y);
        touch_frame();
        frame();
        present();
    }
    now += step_ms;
    touch(utest_result, FOCAL_TOUCH_ENDED, x1, y);
    touch_frame();
}

static uint16_t layer_of(uint32_t id)
{
    return Focal_Layer_find(&tree, id);
}

static void reset_app(void)
{
    Focal_reset(ui);
    memset(&app, 0, sizeof app);
    app.depth = 1;
    app.show_navigation = 1;
    app.selected_tab = -1;
    app.revision = 1;
    now += 1000;
}

/* ---- Checks ------------------------------------------------------------ */

static const struct Focal_PushStyle nav_push = {0.3f, 1.0f, 0.0f};

/* Layers in the tree (removed slots have no id). */
static unsigned int live_layers(void)
{
    unsigned int live = 0;
    for (uint16_t i = 0; i < tree.count; ++i) live += tree.layers[i].model.id != 0;
    return live;
}

static uint32_t page_id(void) { return navigation_value(NAVIGATION_PAGE, 0); }

static int hidden(uint32_t id)
{
    uint16_t index = layer_of(id);
    return index == FOCAL_LAYER_NONE || (tree.layers[index].model.flags & FOCAL_LAYER_HIDDEN);
}

static unsigned int dim_of(uint32_t id)
{
    const uint16_t index = layer_of(id);
    return index == FOCAL_LAYER_NONE ? 0 : tree.layers[index].model.dim;
}

static unsigned int held_pages(void)
{
    unsigned int held = 0;
    for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i)
        held += navigation_value(NAVIGATION_RETAINED, i) != 0;
    return held;
}

static unsigned int retained_layers(void)
{
    unsigned int layers = 0;
    for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i)
        if (navigation_value(NAVIGATION_RETAINED, i) != 0)
            layers += navigation_value(NAVIGATION_RETAINED_LAYERS, i);
    return layers;
}

static void declare_depth(uint32_t depth)
{
    app.depth = depth;
    ++app.revision;
}

/* Frames 16 ms apart after the frame showing a change is presented, each
 * compared with `expect` advanced by the same time: the component moves
 * exactly as the transition it is built on. Stores the frames run. */
static void follow(int *utest_result, int *frames_out,
                   uint16_t (*front)(void),
                   struct Focal_Transition *expect,
                   const struct Focal_PushStyle *style, const char *what)
{
    int frames = 0;
    struct Focal_TransitionSample sample;
    (void)what;
    Focal_TransitionSample_begin(&sample, expect, 1);
    present();
    while (expect->moving && frames < 200) {
        now += 16;
        frame();
        present();
        (void)Focal_TransitionSample_advance(&sample, expect, 16.0f);
        uint16_t layer = front();
        /* The front's position goes through progress, as today's does. */
        float x = Focal_PushValues(style, Focal_Transition_progress(expect),
                                     expect->closed, HEIGHT).front_x;
        /* A page that left is gone in the frame its motion ends. */
        if (layer == FOCAL_LAYER_NONE && !expect->moving) break;
        EXPECT_TRUE(layer != FOCAL_LAYER_NONE);
        if (layer != FOCAL_LAYER_NONE) EXPECT_NEAR(x, tree.layers[layer].model.position_x, 0.01f);
        ++frames;
    }
    *frames_out = frames;
    if (Focal_error(ui)) fprintf(stderr, "DEBUG settle error %s\n", Focal_errorName(ui));
}

static uint16_t live_page(void) { return layer_of(page_id()); }
static uint16_t leaving_page(void) { return layer_of(navigation_value(NAVIGATION_LEAVING, 0)); }
static const struct Focal_Transition no_popup_motion;
static void read_popup_motion(void *context)
{
    *(const struct Focal_Transition **)context =
        Focal_Presentation_motion(app.popup_id);
}
static const struct Focal_Transition *popup_motion(void)
{
    const struct Focal_Transition *motion = 0;
    Focal_step(ui, read_popup_motion, &motion);
    return motion ? motion : &no_popup_motion;
}
static uint16_t panel(void) { return layer_of(Focal_Presentation_panelID(app.popup_id)); }

UTEST(components, push_and_back)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    struct Focal_Transition expect = {0};
    const uint32_t rows1 = CLAY_IDI("rows", 1).id, rows2 = CLAY_IDI("rows", 2).id;
    uint16_t layers_before;
    int frames;

    EXPECT_TRUE(Focal_focusLayer(ui) == rows1);
    for (int i = 0; i < 3; ++i) {
        now += 50;
        EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN));
        settle();
    }
    EXPECT_TRUE(app.rows[1] && app.rows[1]->focused == 3);
    layers_before = (uint16_t)live_layers();

    /* Push: the root page is kept underneath, renamed and not hit; the
     * frame showing the new page has it at the trailing edge. */
    declare_depth(2);
    now += 16;
    frame();
    EXPECT_TRUE(!Focal_error(ui));
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_PUSHING);
    EXPECT_TRUE(held_pages() == 1 && navigation_value(NAVIGATION_DEPTH, 0) - 1u == 1);
    uint16_t kept = layer_of(navigation_value(NAVIGATION_RETAINED, 0));
    EXPECT_TRUE(kept != FOCAL_LAYER_NONE && !(tree.layers[kept].model.flags & FOCAL_LAYER_INTERACTIVE));
    EXPECT_TRUE(layer_of(rows1) == FOCAL_LAYER_NONE);
    EXPECT_TRUE(live_page() != FOCAL_LAYER_NONE && tree.layers[live_page()].model.position_x == WIDTH);
    EXPECT_TRUE(Focal_Presentation_waiting(ui));
    EXPECT_TRUE(hidden(navigation_value(NAVIGATION_SCRIM, 0)) &&
           !hidden(navigation_value(NAVIGATION_SHADOW, 0)) && !hidden(navigation_value(NAVIGATION_RETAINED, 0)));
    EXPECT_TRUE(Focal_focusLayer(ui) == rows2);

    /* Presented: the 500 ms navigation spring, frame for frame. */
    Focal_Transition_setNavigationTarget(&expect, 0, WIDTH);
    Focal_Transition_setNavigationTarget(&expect, 1, WIDTH);
    follow(utest_result, &frames, live_page, &expect, &nav_push, "push");
    EXPECT_TRUE(frames >= 28 && frames <= 33);
    settle();
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_REST);
    EXPECT_TRUE(hidden(navigation_value(NAVIGATION_SCRIM, 0)) &&
           hidden(navigation_value(NAVIGATION_SHADOW, 0)) && hidden(navigation_value(NAVIGATION_RETAINED, 0)));
    EXPECT_TRUE(app.rows[2] && app.rows[2]->focused == 0);

    /* Back: the pushed page leaves above the root page, which is live again
     * with its focus and list state. */
    uint32_t pushed_rows = layer_of(rows2) != FOCAL_LAYER_NONE;
    EXPECT_TRUE(pushed_rows);
    declare_depth(1);
    now += 16;
    frame();
    EXPECT_TRUE(!Focal_error(ui));
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_POPPING && navigation_popping());
    EXPECT_TRUE(leaving_page() != FOCAL_LAYER_NONE && layer_of(rows2) == FOCAL_LAYER_NONE);
    EXPECT_TRUE(layer_of(rows1) != FOCAL_LAYER_NONE && held_pages() == 0);
    EXPECT_TRUE(Focal_focusLayer(ui) == rows1);
    EXPECT_TRUE(app.rows[1] && app.rows[1]->focused == 3);
    EXPECT_TRUE(tree.layers[leaving_page()].model.position_x == 0.0f);
    expect.initialized = 1;
    Focal_Transition_setNavigationTarget(&expect, 0, WIDTH);
    follow(utest_result, &frames, leaving_page, &expect, &nav_push, "pop");
    EXPECT_TRUE(frames >= 28 && frames <= 33);
    settle();
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_REST);
    EXPECT_TRUE(navigation_value(NAVIGATION_LEAVING, 0) == 0 &&
           layer_of(navigation_value(NAVIGATION_LEAVING, 0)) == FOCAL_LAYER_NONE);
    EXPECT_TRUE(live_layers() == layers_before);
    EXPECT_TRUE(dim_of(page_id()) == 0);
    EXPECT_TRUE(!Focal_error(ui));
}

/* The push's last frame shows before its underlay goes: the draw moves the
 * page to rest, and its owner removes the underlay and scrim in the next
 * frame. */
UTEST(components, push_end_shows_before_its_underlay_goes)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();
    declare_depth(2);
    int frames = 0;
    do {
        now += 16;
        frame();
        present();
    } while (!(live_page() != FOCAL_LAYER_NONE &&
               tree.layers[live_page()].model.position_x == 0.0f) && ++frames < 600);
    ASSERT_TRUE(frames < 600);
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_PUSHING &&
                dim_of(navigation_value(NAVIGATION_RETAINED, 0)) == 77);
    now += 16;
    frame();
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_REST &&
                hidden(navigation_value(NAVIGATION_SCRIM, 0)));
    EXPECT_TRUE(!Focal_error(ui));
}

/* A drawer that leaves the dim to others may let the page show through what
 * it draws, so black over its item would darken that part twice. The black
 * layer covers the whole page instead, through the push, the pop and a change
 * of the drawer between them. */
UTEST(components, a_page_with_a_drawer_that_does_not_dim_goes_under_the_black_layer)
{
    ASSERT_TRUE(setup());
    reset_app();
    app.drawer = 3;
    settle();
    undimmed_drawers = 1u << 2;
    declare_depth(2);
    for (int i = 0; i < 12; ++i) {
        now += 16;
        frame();
        present();
    }
    const uint32_t underneath = navigation_value(NAVIGATION_RETAINED, 0);
    const uint32_t scrim = navigation_value(NAVIGATION_SCRIM, 0);
    ASSERT_TRUE(navigation_phase() == FOCAL_NAVIGATION_PUSHING);
    EXPECT_FALSE(hidden(scrim));
    EXPECT_EQ(0u, dim_of(underneath));
    const float black = tree.layers[layer_of(scrim)].model.opacity;
    EXPECT_TRUE(black > 0.0f && black < 0.3f);

    /* Once the drawer dims, the page carries what the layer showed. */
    undimmed_drawers = 0;
    ++app.revision;
    now += 16;
    frame();
    EXPECT_TRUE(hidden(scrim));
    EXPECT_TRUE(dim_of(underneath) >= (unsigned int)(black * 255.0f));
    undimmed_drawers = 1u << 2;
    ++app.revision;
    now += 16;
    frame();
    EXPECT_FALSE(hidden(scrim));
    EXPECT_EQ(0u, dim_of(underneath));
    settle();
    EXPECT_TRUE(hidden(scrim));

    declare_depth(1);
    for (int i = 0; i < 6; ++i) {
        now += 16;
        frame();
        present();
    }
    ASSERT_TRUE(navigation_phase() == FOCAL_NAVIGATION_POPPING);
    EXPECT_FALSE(hidden(scrim));
    EXPECT_EQ(0u, dim_of(page_id()));
    settle();
    EXPECT_TRUE(hidden(scrim));
    EXPECT_EQ(0u, dim_of(page_id()));
    EXPECT_TRUE(!Focal_error(ui));
    undimmed_drawers = 0;
}

UTEST(components, back_swipe)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    const uint32_t rows1 = CLAY_IDI("rows", 1).id;
    declare_depth(2);
    settle();
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_REST && app.depth == 2);

    /* A short, slow pan from the edge follows the finger and springs back. */
    touch(utest_result, FOCAL_TOUCH_BEGAN, 5.0f, 240.0f);
    touch_frame();
    for (int i = 1; i <= 8; ++i) {
        now += 30;
        touch(utest_result, FOCAL_TOUCH_MOVED, 5.0f + 10.0f * i, 240.0f);
        touch_frame();
        frame();
        present();
    }
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_TRACKING);
    EXPECT_TRUE(tree.layers[live_page()].model.position_x > 40.0f && tree.layers[live_page()].model.position_x <= 85.0f);
    EXPECT_TRUE(!hidden(navigation_value(NAVIGATION_RETAINED, 0)) && hidden(navigation_value(NAVIGATION_SCRIM, 0)));
    /* The page underneath carries the scrim as its dim. */
    EXPECT_TRUE(dim_of(navigation_value(NAVIGATION_RETAINED, 0)) > 50 &&
                dim_of(navigation_value(NAVIGATION_RETAINED, 0)) < 77 && dim_of(page_id()) == 0);
    now += 200;
    touch(utest_result, FOCAL_TOUCH_ENDED, 85.0f, 240.0f);
    touch_frame();
    settle();
    EXPECT_TRUE(app.back_calls == 0 && app.depth == 2);
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_REST &&
           tree.layers[live_page()].model.position_x == 0.0f);

    /* A quick pan from the edge goes back. */
    swipe(utest_result, 5.0f, 420.0f, 240.0f, 6, 16.0);
    EXPECT_TRUE(app.back_calls == 1 && app.depth == 1);
    now += 16;
    frame();
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_POPPING &&
           leaving_page() != FOCAL_LAYER_NONE &&
           tree.layers[leaving_page()].model.position_x > 300.0f);
    settle();
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_REST && layer_of(rows1) != FOCAL_LAYER_NONE &&
           Focal_focusLayer(ui) == rows1);

    /* At the root nothing goes back. */
    swipe(utest_result, 5.0f, 420.0f, 240.0f, 6, 16.0);
    settle();
    EXPECT_TRUE(app.back_calls == 1 && app.depth == 1);
    EXPECT_TRUE(!Focal_error(ui));
}

UTEST(components, queries_by_element_id)
{
    ASSERT_TRUE(setup());
    reset_app();
    struct Focal_LazyRows rows;
    struct Focal_ScrollMetrics metrics;
    Clay_BoundingBox bounds;
    const uint32_t absent = CLAY_ID("absent").id;
    EXPECT_TRUE(!query_rows( absent, &rows));
    EXPECT_TRUE(rows.resting_first == 0 && rows.resting_end == 0);
    EXPECT_TRUE(!query_metrics( absent, &metrics));
    EXPECT_TRUE(metrics.viewport.height == 0 && metrics.offset == 0);
    EXPECT_TRUE(!query_scroll_to( absent, 100, 1, (uint32_t)now));
    EXPECT_TRUE(!query_panel_bounds( absent, &bounds));
    settle();
    const uint32_t list = CLAY_IDI("rows", 1).id;
    EXPECT_TRUE(query_rows( list, &rows));
    EXPECT_TRUE(rows.resting_end > rows.resting_first);
    const uint32_t scroll = app.rows[1]->view->clip_id;
    EXPECT_TRUE(query_metrics( scroll, &metrics));
    EXPECT_TRUE(metrics.viewport.height > 0 && metrics.viewport.width > 0);
    EXPECT_TRUE(query_scroll_to( scroll, 300, 1, (uint32_t)now));
    settle();
    EXPECT_TRUE(query_metrics( scroll, &metrics) && metrics.offset == 300);
    EXPECT_TRUE(query_rows( list, &rows) && rows.resting_first > 0);
    query_trim( list);
    EXPECT_TRUE(app.rows[1]->first_cell == rows.visible_first);
    EXPECT_TRUE(app.rows[1]->cell_count == rows.visible_end - rows.visible_first);
    app.presented = 1;
    ++app.revision;
    settle();
    EXPECT_TRUE(query_panel_bounds(app.popup_id, &bounds));
    EXPECT_TRUE(bounds.width == 320);
    EXPECT_TRUE(bounds.y == 100);
}

UTEST(components, presentation)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    struct Focal_Transition expect = {0};
    const uint32_t rows1 = CLAY_IDI("rows", 1).id, options = CLAY_ID("options").id;
    const uint32_t scrim = Focal_Presentation_scrimID(app.popup_id);
    int frames;

    EXPECT_TRUE(Focal_focusLayer(ui) == rows1);
    app.presented = 1;
    ++app.revision;
    now += 16;
    frame();
    EXPECT_TRUE(app.presented && popup_motion()->moving);
    EXPECT_TRUE(panel() != FOCAL_LAYER_NONE && tree.layers[panel()].model.position_x == 344.0f);
    uint16_t anchor = layer_of(Focal_Presentation_anchorID(app.popup_id));
    EXPECT_TRUE(anchor != FOCAL_LAYER_NONE && tree.layers[anchor].model.parent == panel());
    EXPECT_TRUE(layer_of(scrim) != FOCAL_LAYER_NONE && fabsf(tree.layers[layer_of(scrim)].model.opacity) < 1e-6f);
    EXPECT_TRUE(Focal_focusLayer(ui) == options);
    EXPECT_TRUE(Focal_Presentation_waiting(ui));

    Focal_Transition_setTarget(&expect, 0, 344.0f, 180);
    Focal_Transition_setTarget(&expect, 1, 344.0f, 180);
    follow(utest_result, &frames, panel, &expect, &popup_style.push, "present");
    settle();
    EXPECT_TRUE(frames > 3 && frames < 40);
    EXPECT_TRUE(tree.layers[panel()].model.position_x == 0.0f &&
           fabsf(tree.layers[layer_of(scrim)].model.opacity - 0.4f) < 1e-6f);
    EXPECT_TRUE(app.options && app.options->focused == 6);
    EXPECT_TRUE(app.options && app.options->view &&
           app.options->view->physics.offset == 6 * ROW - (200.0f - ROW) / 2.0f);

    /* Modal: keys stop at the presentation. */
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN) && app.options->focused == 7);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT) && app.presented);
    settle();

    /* BACK dismisses: focus returns at once, the panel slides out, and the
     * content is gone once it is out. */
    EXPECT_TRUE(key(FOCAL_BACK, 0));
    EXPECT_TRUE(app.dismiss_calls == 1 && !app.presented);
    EXPECT_TRUE(Focal_focusLayer(ui) == rows1);
    expect.initialized = 1;
    Focal_Transition_setTarget(&expect, 0, 344.0f, 180);
    now += 16;
    frame();
    EXPECT_TRUE(!app.presented && popup_motion()->moving);
    follow(utest_result, &frames, panel, &expect, &popup_style.push, "dismiss");
    settle();
    EXPECT_TRUE(app.dismissed_calls == 1 && !popup_motion()->moving);
    EXPECT_TRUE(panel() == FOCAL_LAYER_NONE && layer_of(scrim) == FOCAL_LAYER_NONE &&
           layer_of(options) == FOCAL_LAYER_NONE);

    /* LEFT dismisses; so does a tap on the scrim. */
    app.presented = 1;
    ++app.revision;
    settle();
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT) && app.dismiss_calls == 2);
    settle();
    app.presented = 1;
    ++app.revision;
    settle();
    touch(utest_result, FOCAL_TOUCH_BEGAN, 100.0f, 400.0f);
    touch_frame();
    now += 40;
    touch(utest_result, FOCAL_TOUCH_ENDED, 100.0f, 400.0f);
    touch_frame();
    EXPECT_TRUE(app.dismiss_calls == 3);
    settle();
    EXPECT_TRUE(!popup_motion()->moving);

    /* The dismiss pan from the panel's leading edge. */
    app.presented = 1;
    ++app.revision;
    settle();
    swipe(utest_result, 410.0f, 715.0f, 200.0f, 6, 16.0);
    EXPECT_TRUE(app.dismiss_calls == 4 && !app.presented);
    EXPECT_TRUE(Focal_focusLayer(ui) == rows1);
    settle();
    EXPECT_TRUE(!popup_motion()->moving && app.dismissed_calls == 4);
    EXPECT_TRUE(!Focal_error(ui));
}

UTEST(components, reduced_motion)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    const uint32_t rows1 = CLAY_IDI("rows", 1).id;
    const uint32_t rows2 = CLAY_IDI("rows", 2).id;
    Focal_setReducedMotion(ui, 1);
    declare_depth(2);
    frame();
    ASSERT_TRUE(live_page() != FOCAL_LAYER_NONE);
    EXPECT_TRUE(tree.layers[live_page()].model.position_x == 0.0f);
    EXPECT_TRUE(navigation_phase() == FOCAL_NAVIGATION_REST);
    EXPECT_TRUE(!Focal_Presentation_waiting(ui));
    EXPECT_TRUE(held_pages() == 1 && Focal_focusLayer(ui) == rows2);

    declare_depth(1);
    frame();
    EXPECT_TRUE(leaving_page() == FOCAL_LAYER_NONE);
    EXPECT_TRUE(held_pages() == 0 && Focal_focusLayer(ui) == rows1);

    app.presented = 1;
    ++app.revision;
    frame();
    ASSERT_TRUE(panel() != FOCAL_LAYER_NONE);
    EXPECT_TRUE(tree.layers[panel()].model.position_x == 0.0f);
    EXPECT_TRUE(!popup_motion()->moving && !Focal_Presentation_waiting(ui));
    EXPECT_TRUE(key(FOCAL_BACK, 0));
    EXPECT_TRUE(Focal_focusLayer(ui) == rows1);
    settle();
    EXPECT_TRUE(panel() == FOCAL_LAYER_NONE);
    EXPECT_TRUE(app.dismiss_calls == 1 && app.dismissed_calls == 1);
    EXPECT_TRUE(!Focal_error(ui));
}

UTEST(components, signed_presentation_transition)
{
    struct Focal_Transition transition = {0};
    const struct Focal_PushStyle style = {0, 1.0f, 0.0f, -48.0f};
    struct Focal_TransitionSample sample;
    Focal_Transition_setTarget(&transition, 0, -412.0f, 460);
    EXPECT_TRUE(transition.offset == -412.0f);
    EXPECT_TRUE(Focal_Transition_progress(&transition) == 0.0f);

    Focal_Transition_setTarget(&transition, 1, -412.0f, 460);
    transition.offset = -206.0f;
    EXPECT_TRUE(fabsf(Focal_Transition_progress(&transition) - 0.5f) < 1e-6f);
    const struct Focal_PushValues values = Focal_PushValues(
        &style, Focal_Transition_progress(&transition), transition.closed, HEIGHT);
    EXPECT_TRUE(values.front_x == -206.0f && values.underneath_x == 24.0f);

    transition.offset = -412.0f;
    transition.elapsed_ms = 0.0f;
    transition.moving = 1;
    Focal_TransitionSample_begin(&sample, &transition, 1);
    EXPECT_TRUE(Focal_TransitionSample_advance(&sample, &transition, 16.0f));
    EXPECT_TRUE(transition.offset > -412.0f && transition.offset < 0.0f);

    memset(&transition, 0, sizeof transition);
    Focal_Transition_setBezierTarget(&transition, 0, -412.0f, 460,
                                     0.22f, 1.0f, 0.36f, 1.0f);
    Focal_Transition_setBezierTarget(&transition, 1, -412.0f, 460,
                                     0.22f, 1.0f, 0.36f, 1.0f);
    Focal_TransitionSample_begin(&sample, &transition, 1);
    EXPECT_TRUE(Focal_TransitionSample_advance(&sample, &transition, 230.0f));
    EXPECT_TRUE(transition.offset < -10.0f && transition.offset > -60.0f);
    EXPECT_TRUE(!Focal_TransitionSample_advance(&sample, &transition, 230.0f));
    EXPECT_TRUE(transition.offset == 0.0f);

    memset(&transition, 0, sizeof transition);
    Focal_Transition_setTarget(&transition, 0, -412.0f, 460);
    Focal_Transition_drag(&transition, -100.0f, -400.0f, 0, 1.0);
    Focal_Transition_drag(&transition, -160.0f, -400.0f, 60000, 21.0);
    Focal_Transition_drag(&transition, -220.0f, -400.0f, 120000, 41.0);
    EXPECT_TRUE(Focal_Transition_releaseDecision(&transition, -400.0f, 180000));

    memset(&transition, 0, sizeof transition);
    transition.initialized = 1;
    transition.closed = 100.0f;
    transition.start = transition.offset = 120.0f;
    transition.target = 100.0f;
    transition.target_open = 0;
    transition.duration_ms = 460.0f;
    transition.omega = 10000.0f / 460.0f;
    transition.moving = 1;
    Focal_TransitionSample_begin(&sample, &transition, 1);
    EXPECT_TRUE(Focal_TransitionSample_advance(&sample, &transition, 16.0f));
    EXPECT_TRUE(transition.offset > 100.0f);
}

struct member_bounds {
    uint32_t group, member;
    Clay_BoundingBox box;
    int found;
};

static void member_bounds_read(void *context)
{
    struct member_bounds *read = context;
    read->found = Focal_FocusGroup_memberBounds(read->group, read->member, &read->box);
}

static int near(float value, float expected)
{
    return value > expected - 0.5f && value < expected + 0.5f;
}

UTEST(components, focus_groups)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    const uint32_t rail = CLAY_ID("rail").id, rows1 = CLAY_IDI("rows", 1).id;
    EXPECT_TRUE(Focal_focusLayer(ui) == rows1);
    /* The list leaves LEFT to its group, which passes it to the rail. */
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT));
    EXPECT_TRUE(Focal_focusLayer(ui) == rail && Focal_focusElement(ui) == CLAY_IDI("tab", 0).id);
    settle();
    EXPECT_TRUE(app.rail_member == CLAY_IDI("tab", 0).id);
    /* Moves within the rail, wrapping. */
    const int expected[] = {1, 2, 0};
    for (int i = 0; i < 3; ++i) {
        EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN));
        EXPECT_TRUE(Focal_focusElement(ui) == CLAY_IDI("tab", expected[i]).id);
    }
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_UP) && Focal_focusElement(ui) == CLAY_IDI("tab", 2).id);
    EXPECT_TRUE(key(FOCAL_ACTIVATE, 0) && app.selected_tab == 2);
    /* RIGHT passes focus to the rows group, which enters its list. */
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT) && Focal_focusLayer(ui) == rows1);
    settle();
    EXPECT_TRUE(app.rail_member == 0);
    EXPECT_TRUE(app.rows_member == rows1);
    /* The rail remembers its member. */
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT) && Focal_focusElement(ui) == CLAY_IDI("tab", 2).id);
    settle();
    EXPECT_TRUE(app.rows_member == 0);
    /* A tap on a tab focuses and selects it. */
    touch(utest_result, FOCAL_TOUCH_BEGAN, 40.0f, 1.5f * ROW);
    touch_frame();
    now += 40;
    touch(utest_result, FOCAL_TOUCH_ENDED, 40.0f, 1.5f * ROW);
    touch_frame();
    EXPECT_TRUE(app.selected_tab == 1 && Focal_focusElement(ui) == CLAY_IDI("tab", 1).id);
    /* No group neighbor LEFT of the rail: the move goes on up the chain. */
    EXPECT_TRUE(!key(FOCAL_MOVE, FOCAL_LEFT));
    settle();
    /* A member's box is known whether or not focus is on it. */
    struct member_bounds focused = {rail, CLAY_IDI("tab", 1).id};
    struct member_bounds other = {rail, CLAY_IDI("tab", 2).id};
    struct member_bounds stranger = {rail, rows1};
    Focal_step(ui, member_bounds_read, &focused);
    Focal_step(ui, member_bounds_read, &other);
    Focal_step(ui, member_bounds_read, &stranger);
    EXPECT_TRUE(focused.found && other.found && !stranger.found);
    EXPECT_TRUE(near(focused.box.width, RAIL) && near(focused.box.height, ROW));
    EXPECT_TRUE(focused.box.y <= 1.5f * ROW && 1.5f * ROW < focused.box.y + ROW);
    EXPECT_TRUE(near(other.box.x, focused.box.x) && near(other.box.y, focused.box.y + ROW));
    EXPECT_TRUE(near(other.box.width, RAIL) && near(other.box.height, ROW));
    EXPECT_TRUE(!Focal_error(ui));
}

/* What went away is found by no id, and is on no list the toolkit walks. */
UTEST(components, released_components_leave_the_toolkit_lists)
{
    struct Focal_LazyRows rows;
    struct Focal_ScrollMetrics metrics;
    const uint32_t list = CLAY_IDI("rows", 1).id, scroll = CLAY_IDI("scroll", 1).id;
    ASSERT_TRUE(setup());
    reset_app();
    for (int pass = 0; pass < 2; ++pass) {
        app.show_navigation = 1;
        app.control = 1;
        declare_depth(2);
        settle();
        EXPECT_TRUE(ui->controls != 0);
        app.control = 0;
        declare_depth(1);
        settle();
        EXPECT_TRUE(ui->controls == 0);
        EXPECT_TRUE(query_rows(list, &rows) && query_metrics(scroll, &metrics));
        /* Declared again and again, each is on its list once. */
        EXPECT_TRUE(ui->lazy_lists && !ui->lazy_lists->next);
        EXPECT_TRUE(ui->scroll_views && !ui->scroll_views->next);
        app.show_navigation = 0;
        ++app.revision;
        settle();
        EXPECT_TRUE(!query_rows(list, &rows) && !query_metrics(scroll, &metrics));
        EXPECT_TRUE(!ui->lazy_lists && !ui->scroll_views);
    }
    app.show_navigation = 1;
    declare_depth(1);
    settle();
    EXPECT_TRUE(ui->lazy_lists && ui->scroll_views);
    Focal_reset(ui);
    EXPECT_TRUE(!ui->lazy_lists && !ui->scroll_views && !ui->controls);
    EXPECT_TRUE(!Focal_error(ui));
}

UTEST(components, cleanup)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    app.show_probe = 1;
    ++app.revision;
    settle();
    EXPECT_TRUE(app.probe_cleanups == 0);
    app.show_probe = 0;
    ++app.revision;
    settle();
    EXPECT_TRUE(app.probe_cleanups == 1);
    settle();
    EXPECT_TRUE(app.probe_cleanups == 1);

    /* A stack that stops being declared lets go of its pages. */
    declare_depth(2);
    settle();
    declare_depth(3);
    settle();
    EXPECT_TRUE(held_pages() == 2);
    app.show_navigation = 0;
    ++app.revision;
    settle();
    EXPECT_TRUE(held_pages() == 0 && navigation_value(NAVIGATION_DEPTH, 0) == 0);
    EXPECT_TRUE(retained_layers() == 0);
    EXPECT_TRUE(live_layers() == 1);
    app.show_navigation = 1;
    declare_depth(1);
    settle();
    EXPECT_TRUE(layer_of(CLAY_IDI("rows", 1).id) != FOCAL_LAYER_NONE);

    /* Reset cleans up every component. */
    app.show_probe = 1;
    ++app.revision;
    settle();
    Focal_reset(ui);
    EXPECT_TRUE(app.probe_cleanups == 2);
    EXPECT_TRUE(!Focal_error(ui));
}

/* ---- Motion and touches across a change of page ------------------------ */

static struct Focal_ScrollMetrics scroll_metrics(uint32_t depth)
{
    struct Focal_ScrollMetrics metrics;
    (void)query_metrics(CLAY_IDI("scroll", depth).id, &metrics);
    return metrics;
}

static float indicator_alpha(uint32_t depth)
{
    const uint16_t bar = layer_of(app.rows[depth]->view->indicator_id);
    return bar == FOCAL_LAYER_NONE ? -1.0f : tree.layers[bar].model.opacity;
}

/* Drag the list under the finger, which stays down. */
static void hold_list(int *utest_result, float from, float to)
{
    touch(utest_result, FOCAL_TOUCH_BEGAN, 400.0f, from);
    touch_frame();
    for (int i = 1; i <= 6; ++i) {
        now += 40;
        touch(utest_result, FOCAL_TOUCH_MOVED, 400.0f, from + (to - from) * (float)i / 6.0f);
        touch_frame();
        frame();
        present();
    }
}

static void lift(int *utest_result, float y)
{
    now += 100;
    touch(utest_result, FOCAL_TOUCH_ENDED, 400.0f, y);
    touch_frame();
}

/* The page comes back at rest and scrolls to a key as it did before. */
static void expect_live_list(int *utest_result)
{
    EXPECT_EQ(FOCAL_SCROLL_REST, scroll_metrics(1).phase);
    for (int i = 0; i < 90; ++i) { now += 16; frame(); present(); }
    EXPECT_EQ(0.0f, indicator_alpha(1));
    const float before = scroll_metrics(1).offset;
    for (int i = 0; i < 24; ++i) EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN));
    settle();
    EXPECT_EQ(FOCAL_SCROLL_REST, scroll_metrics(1).phase);
    EXPECT_GT(scroll_metrics(1).offset, before);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A page pushed while a finger drags the list: the drag ends with it. */
UTEST(components, push_ends_the_list_drag_it_covers)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();
    hold_list(utest_result, 400.0f, 250.0f);
    EXPECT_EQ(FOCAL_SCROLL_DRAG, scroll_metrics(1).phase);
    declare_depth(2);
    settle();
    lift(utest_result, 250.0f);
    declare_depth(1);
    settle();
    expect_live_list(utest_result);
}

/* The same with the list pulled past its top. */
UTEST(components, push_ends_the_overscroll_it_covers)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();
    hold_list(utest_result, 150.0f, 400.0f);
    EXPECT_LT(scroll_metrics(1).offset, 0.0f);
    declare_depth(2);
    settle();
    lift(utest_result, 400.0f);
    declare_depth(1);
    settle();
    EXPECT_EQ(0.0f, scroll_metrics(1).offset);
    expect_live_list(utest_result);
}

/* A page pushed while the list still scrolls to the row a key focused: it
 * is at that row, at rest, when the page comes back. */
UTEST(components, push_ends_the_scroll_it_covers)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();
    for (int i = 0; i < 14; ++i) EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN));
    for (int i = 0; i < 4; ++i) { now += 16; frame(); present(); }
    EXPECT_EQ(FOCAL_SCROLL_FOCUS, scroll_metrics(1).phase);
    declare_depth(2);
    settle();
    declare_depth(1);
    settle();
    EXPECT_GE(scroll_metrics(1).offset, 15 * ROW - HEIGHT);
    expect_live_list(utest_result);
}

/* ---- A finger on a page in motion -------------------------------------- */

/* The page a finger catches part way moves on from where it is shown. The
 * finger lands just inside the page's leading edge, `left` when open. */
static void catch_page(int *utest_result, uint16_t (*page)(void), float left, float y)
{
    const float shown = tree.layers[page()].model.position_x;
    const float grab_x = left + shown + 5.0f;
    ASSERT_TRUE(shown > 20.0f);
    touch(utest_result, FOCAL_TOUCH_BEGAN, grab_x, y);
    touch_frame();
    float previous = shown;
    for (int i = 1; i <= 10; ++i) {
        now += 8;
        touch(utest_result, FOCAL_TOUCH_MOVED, grab_x + 6.0f * (float)i, y);
        touch_frame();
        frame();
        present();
        ASSERT_TRUE(page() != FOCAL_LAYER_NONE);
        const float x = tree.layers[page()].model.position_x;
        /* Moving on under its spring until the drag begins, then with the
         * finger: never a jump either way. */
        EXPECT_LT(fabsf(x - previous), 45.0f);
        previous = x;
    }
    now += 200;
    touch(utest_result, FOCAL_TOUCH_CANCELED, grab_x + 60.0f, y);
    touch_frame();
    settle();
    EXPECT_EQ(0.0f, tree.layers[page()].model.position_x);
    EXPECT_EQ(0, Focal_error(ui));
}

static void run_until_shown_below(uint16_t (*page)(void), float x)
{
    for (int i = 0; i < 60; ++i) {
        now += 16;
        frame();
        present();
        if (page() != FOCAL_LAYER_NONE && tree.layers[page()].model.position_x < x) return;
    }
}

UTEST(components, back_pan_catches_a_page_sliding_in)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();
    declare_depth(2);
    run_until_shown_below(live_page, 260.0f);
    EXPECT_EQ(FOCAL_NAVIGATION_PUSHING, navigation_phase());
    catch_page(utest_result, live_page, 0.0f, 240.0f);
}

UTEST(components, back_pan_catches_a_page_coming_back)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();
    declare_depth(2);
    settle();
    touch(utest_result, FOCAL_TOUCH_BEGAN, 5.0f, 240.0f);
    touch_frame();
    for (int i = 1; i <= 10; ++i) {
        now += 16;
        touch(utest_result, FOCAL_TOUCH_MOVED, 5.0f + 30.0f * (float)i, 240.0f);
        touch_frame();
        frame();
        present();
    }
    now += 16;
    touch(utest_result, FOCAL_TOUCH_CANCELED, 305.0f, 240.0f);
    touch_frame();
    run_until_shown_below(live_page, 220.0f);
    EXPECT_EQ(FOCAL_NAVIGATION_RETURNING, navigation_phase());
    catch_page(utest_result, live_page, 0.0f, 240.0f);
}

UTEST(components, dismiss_pan_catches_a_panel_sliding_in)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();
    app.presented = 1;
    ++app.revision;
    now += 16;
    frame();
    present();
    run_until_shown_below(panel, 160.0f);
    catch_page(utest_result, panel, 400.0f, 200.0f);
}

/* ---- The page a presentation fades ------------------------------------- */

static float rows_alpha(void)
{
    return tree.layers[layer_of(CLAY_IDI("rows", 1).id)].model.opacity;
}

/* Frames of the fade, none of them more than a frame's worth of it from the
 * one before. */
static void expect_smooth_fade(int *utest_result, int frames)
{
    float previous = rows_alpha();
    for (int i = 0; i < frames; ++i) {
        now += 16;
        frame();
        present();
        EXPECT_LT(fabsf(rows_alpha() - previous), 0.15f);
        previous = rows_alpha();
    }
}

UTEST(components, page_fade_turns_around_from_what_is_shown)
{
    ASSERT_TRUE(setup());
    reset_app();
    app.fades = 1;
    settle();
    EXPECT_EQ(1.0f, rows_alpha());
    app.presented = 1;
    ++app.revision;
    expect_smooth_fade(utest_result, 6);
    EXPECT_TRUE(rows_alpha() > 0.4f && rows_alpha() < 0.8f);
    EXPECT_TRUE(key(FOCAL_BACK, 0));
    expect_smooth_fade(utest_result, 16);
    EXPECT_GT(rows_alpha(), 0.6f);
    app.presented = 1;
    ++app.revision;
    expect_smooth_fade(utest_result, 30);
    settle();
    EXPECT_EQ(0.0f, rows_alpha());
    EXPECT_EQ(0, Focal_error(ui));
}

/* A dismiss pan that comes back leaves the page faded out throughout. */
UTEST(components, page_stays_faded_when_a_dismiss_pan_returns)
{
    ASSERT_TRUE(setup());
    reset_app();
    app.fades = 1;
    settle();
    app.presented = 1;
    ++app.revision;
    settle();
    EXPECT_EQ(0.0f, rows_alpha());
    touch(utest_result, FOCAL_TOUCH_BEGAN, 405.0f, 200.0f);
    touch_frame();
    for (int i = 1; i <= 5; ++i) {
        now += 16;
        touch(utest_result, FOCAL_TOUCH_MOVED, 405.0f + 12.0f * (float)i, 200.0f);
        touch_frame();
        frame();
        present();
    }
    EXPECT_GT(tree.layers[panel()].model.position_x, 20.0f);
    touch(utest_result, FOCAL_TOUCH_CANCELED, 465.0f, 200.0f);
    touch_frame();
    for (int i = 0; i < 30; ++i) {
        now += 16;
        frame();
        present();
        EXPECT_EQ(0.0f, rows_alpha());
    }
    EXPECT_EQ(0.0f, tree.layers[panel()].model.position_x);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(components, layer_budget)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    unsigned int deepest = 0, base = live_layers();
    app.retained_layers = 40;
    ++app.revision;
    settle();
    for (uint32_t depth = 2; depth <= MAX_DEPTH; ++depth) {
        declare_depth(depth);
        settle();
        EXPECT_TRUE(!Focal_error(ui));
        EXPECT_TRUE(retained_layers() <= 40);
        EXPECT_TRUE(tree.count <= LAYERS);
        if (live_layers() > deepest) deepest = live_layers();
    }
    EXPECT_TRUE(held_pages() >= 1 && held_pages() < MAX_DEPTH - 1);
    for (uint32_t depth = MAX_DEPTH - 1; depth >= 1; --depth) {
        declare_depth(depth);
        settle();
        EXPECT_TRUE(!Focal_error(ui));
        EXPECT_TRUE(layer_of(CLAY_IDI("rows", depth).id) != FOCAL_LAYER_NONE &&
               Focal_focusLayer(ui) == CLAY_IDI("rows", depth).id);
    }
    EXPECT_TRUE(held_pages() == 0 && live_layers() == base);
    fprintf(stderr, "layer budget: root page %u layers, deepest stack %u of %u\n", base, deepest, LAYERS);
}

static int dial(int16_t amount)
{
    struct Focal_Event event;
    memset(&event, 0, sizeof event);
    event.kind = FOCAL_ADJUST;
    event.amount = amount;
    event.time_ms = now;
    return Focal_dispatch(ui, &event);
}

UTEST(components, control)
{
    ASSERT_TRUE(setup());
    reset_app();
    settle();

    const uint32_t control = CLAY_ID("control").id, rows = CLAY_IDI("rows", 1).id;
    EXPECT_TRUE(Focal_focusLayer(ui) == rows);
    /* A key handler pushes a control page: a key ahead of its layout waits
     * for it instead of reaching the rows. */
    app.control = 1;
    declare_depth(2);
    focus_control_test(control);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_UP));
    EXPECT_TRUE(app.stepped == 0);
    settle();
    EXPECT_TRUE(app.stepped == 1);
    EXPECT_TRUE(Focal_focusLayer(ui) == control);
    /* Every key is the control's. */
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT) && key(FOCAL_MOVE, FOCAL_RIGHT) &&
           key(FOCAL_MOVE, FOCAL_RIGHT));
    EXPECT_TRUE(app.moved == 1);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN) && key(FOCAL_MOVE, FOCAL_DOWN));
    EXPECT_TRUE(app.stepped == -1);
    EXPECT_TRUE(dial(2) && app.dial_stepped == -2);
    /* A tap names the element. */
    touch(utest_result, FOCAL_TOUCH_BEGAN, 60.0f, 30.0f);
    touch_frame();
    now += 40;
    touch(utest_result, FOCAL_TOUCH_ENDED, 60.0f, 30.0f);
    touch_frame();
    EXPECT_TRUE(app.tapped == CLAY_ID("field").id);
    /* Accepting into the next field page replaces the page; the new control
     * takes focus. */
    app.replace_on_accept = 1;
    EXPECT_TRUE(key(FOCAL_ACTIVATE, 0) && app.accepts == 1);
    settle();
    EXPECT_TRUE(navigation_value(NAVIGATION_DEPTH, 0) == 2 && Focal_focusLayer(ui) == control);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_UP) && app.stepped == 0);
    /* Cancel: focus goes back to the rows, live again after the pop. */
    EXPECT_TRUE(key(FOCAL_BACK, 0) && app.cancels == 1);
    EXPECT_TRUE(Focal_focusLayer(ui) == rows);
    settle();
    EXPECT_TRUE(navigation_value(NAVIGATION_DEPTH, 0) == 1 && layer_of(rows) != FOCAL_LAYER_NONE &&
           layer_of(control) == FOCAL_LAYER_NONE);
    EXPECT_TRUE(Focal_focusLayer(ui) == rows);
    EXPECT_TRUE(!Focal_error(ui));
}

/* A failed declaration must not run content or open unbalanced Clay elements. */
static void exhausted_scroll(const void *props)
{
    unsigned int *entered = (unsigned int *)props;
    FOCAL_COMPONENT(ScrollRecordProbe) {
        (void)FOCAL_STATE(uint32_t);
    }
    FOCAL_SCROLL_VIEW(CLAY_ID("exhausted-scroll"), &scroll_style,
                      .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
        ++*entered;
    }
    CLAY(CLAY_ID("after-failed-scroll"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(60)}}}) {}
}

UTEST(components, scroll_state_record)
{
    unsigned int entered = 0;
    ASSERT_TRUE(setup());
    (void)Focal_frame(ui, exhausted_scroll, &entered, 1, 0);
    EXPECT_TRUE(!Focal_error(ui));
    EXPECT_TRUE(entered == 1);
    EXPECT_TRUE(Focal_ScrollView_current() == 0);
    EXPECT_TRUE(!Focal_layoutError(ui));
}

static void nested_scroll(unsigned int depth, unsigned int *entered)
{
    FOCAL_SCROLL_VIEW(CLAY_IDI("nested-scroll", depth), &scroll_style,
                      .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
        ++*entered;
        nested_scroll(depth + 1, entered);
    }
}

static void excessive_scroll_nesting(const void *props)
{
    nested_scroll(0, (unsigned int *)props);
}

UTEST(components, scroll_nesting_exhaustion)
{
    unsigned int entered = 0;
    ASSERT_TRUE(setup());
    (void)Focal_frame(ui, excessive_scroll_nesting, &entered, 1, 0);
    EXPECT_TRUE(Focal_error(ui));
    EXPECT_TRUE(entered == 4);
    EXPECT_TRUE(Focal_ScrollView_current() == 0);
    EXPECT_TRUE(!Focal_layoutError(ui));
}

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {
        .measure = Focal_LayerLayout_measureGlyphs, .measure_context = &glyph_cache,
        .undimmed_drawers = &undimmed_drawers};
    uint16_t root;

    if (ui) Focal_reset(ui);
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, WIDTH, HEIGHT);
    if (!make_ui()) return 0;
    if (Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks) != 0)
        return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    return !Focal_error(ui);
}

UTEST_MAIN()

/* Toolkit checks: a page of a title and a scroll view holding a 100-row lazy
 * list, driven through frames and events. Glyphs are layer-layout's test
 * stand-ins (a 6-pixel glyph advancing 8 pixels). */
#include "focal_lazy_list.h"
#include "x70_glyphs.h"
#include "focal_control.h"
#include "focal_content.h"
#include "focal_focus.h"
#include "utest.h"
#include "focal_scroll_sample.h"
#include "animation_host.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 720.0f
#define HEIGHT 480.0f
#define TITLE 40.0f
#define ROW 40.0f
#define ROWS 100u
#define LAYERS 96
#define ITEMS 8192
#define TEXT_BYTES 8192
#define ELEMENTS 256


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
static struct x70_glyphs glyph_cache;
static void *clay_memory;
static uint16_t root_layer;

static int setup_toolkit(const struct Focal_LayerLayoutHooks *hooks);
static void empty_step(void *context) { (void)context; }

struct focus_call { uint32_t layer, element; };
static void focus_scoped(void *context)
{
    const struct focus_call *target = context;
    Focal_focus(target->layer, target->element);
}
static void focus_test(uint32_t layer, uint32_t element)
{
    const struct focus_call call = {layer, element};
    Focal_step(ui, focus_scoped, (void *)&call);
}
struct list_focus_call { uint32_t id, index, now; };
static void list_focus_scoped(void *context)
{
    const struct list_focus_call *call = context;
    Focal_LazyList_focus(call->id, call->index, call->now);
}
struct touch_down_call { int down; };
struct trim_call { uint32_t id; };
static void trim_scoped(void *context)
{
    struct trim_call *call = context;
    Focal_LazyList_trim(call->id);
}
static void trim_test(struct Focal_LazyList *list)
{
    struct trim_call call = {list->id};
    Focal_step(ui, trim_scoped, &call);
}
static void touch_down_scoped(void *context)
{
    struct touch_down_call *call = context;
    call->down = Focal_Touch_down();
}
static int touch_down_test(void)
{
    struct touch_down_call call = {0};
    Focal_step(ui, touch_down_scoped, &call);
    return call.down;
}
static void list_focus_test(struct Focal_LazyList *list, uint32_t index, uint32_t now)
{
    const struct list_focus_call call = {list->id, index, now};
    Focal_step(ui, list_focus_scoped, (void *)&call);
}
struct pool_probe_state { uint32_t key; };
static struct pool_probe_state *pool_states[2];
static struct Focal_LazyList *rows_state;

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

/* ---- The app ----------------------------------------------------------- */

struct model {
    int show_list;
    uint32_t values_revision;
    uint32_t revision;
    int row_layouts;
    int selected;
    int focus_moves;
    uint32_t first_visible;
    int bar_layouts;
    uint32_t bar_revision;
    int root_events;
    int paged;
    uint32_t heading; /* 1 + a second row that cannot take focus, or 0 */
    uint32_t list_revision; /* the list's content revision, or 0 */
    uint32_t tail; /* rows at the list's end that cannot take focus */
    int no_wrap;
    int no_step_from_none;
    int keys_resume;
    uint32_t fewer; /* rows the list has lost */
    uint32_t screen; /* rows on each of the body's screens, or 0: pages follow the viewport */
    float shorter; /* how much of the display's height another display lacks */
    int glides; /* MENU ANIMATIONS ON: a paged list builds its neighbor pages */
    struct Focal_FocusRequest focus;
};

/* Row 5 cannot take focus. */
#define DISABLED_ROW 5u

static struct model model = {1, 1, 1, 0, -1, 0, 0, 0};

static struct Focal_ScrollViewStyle scroll_style = {
    5.0f, 3.0f, 36.0f, {255, 255, 255, 128}};

static float row_height(const void *context, uint32_t index)
{
    (void)context;
    (void)index;
    return ROW;
}

static unsigned int row_key_calls[ROWS];

static uint32_t row_key(const void *context, uint32_t index)
{
    const struct model *m = context;
    ++row_key_calls[index];
    return (index + 1u) * 0x10000u ^ m->values_revision;
}

static void row(const void *props)
{
    const struct Focal_LazyRow *r = props;
    ++model.row_layouts;
    CLAY(CLAY_ID("row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {16, 16, 12, 12}},
        .interactive = true}) {
        CLAY_TEXT(CLAY_STRING("Row"), CLAY_TEXT_CONFIG({.fontSize = 10,
            .textColor = {255, 255, 255, 255}}));
    }
    (void)r;
}

static void focus_bar(const void *props)
{
    const struct Focal_LazyDecoration *d = props;
    ++model.bar_layouts;
    CLAY(CLAY_ID("bar"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = {0, 90, 200, d->focused ? 255 : 96}}) {}
}

static int can_focus(const void *context, uint32_t index)
{
    const struct model *m = context;
    return index != DISABLED_ROW && index + 1u != m->heading && index + m->tail < ROWS;
}

static int page_break(const void *context, uint32_t index)
{
    return index % ((const struct model *)context)->screen == 0;
}

static void on_rows(void *context, const struct Focal_LazyRows *rows)
{
    ((struct model *)context)->first_visible = rows->resting_first;
}

static void on_select(void *context, uint32_t index)
{
    ((struct model *)context)->selected = (int)index;
}

static void on_focus(void *context, uint32_t index)
{
    (void)index;
    ++((struct model *)context)->focus_moves;
}

/* The app's root: it takes its key 1 and hears every event no component took. */
static int root_respond(void *state, uint16_t layer,
                        const struct Focal_Event *event)
{
    (void)layer;
    ++((struct model *)state)->root_events;
    return event->kind == FOCAL_KEY && event->key == 1;
}

static void page(const void *props)
{
    struct model *m = (struct model *)props;
    rows_state = 0;
    Focal_ownRoot(root_respond, m);
    CLAY(CLAY_ID("page"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
        CLAY(CLAY_ID("title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(TITLE + m->shorter)}}}) {
            CLAY_TEXT(CLAY_STRING("Title"), CLAY_TEXT_CONFIG({.fontSize = 10,
                .textColor = {255, 255, 255, 255}}));
        }
        if (m->show_list) {
            FOCAL_SCROLL_VIEW(CLAY_ID("scroll"), &scroll_style,
                               .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                (rows_state = Focal_LazyList(CLAY_ID("rows"), &(struct Focal_LazyListProps){
                    .count = ROWS - m->fewer, .row_length = row_height, .row = row,
                    .focus = m->focus,
                    .row_key = row_key, .focus_decoration = focus_bar,
                    .focus_decoration_revision = m->bar_revision,
                    .can_focus = can_focus, .on_select = on_select,
                    .on_focus = on_focus, .on_rows = on_rows,
                    .context = m, .focus_margin = ROW, .wraps = (uint8_t)!m->no_wrap,
                    .no_step_from_none = (uint8_t)m->no_step_from_none,
                    .keys_resume_on_screen = (uint8_t)m->keys_resume,
                    .tap_focuses_first = 1, .paging = m->paged ? &Focal_listPaging : 0,
                    .page_break = m->screen ? page_break : 0,
                    .revision = m->list_revision}));
            }
        }
    }
}

static int pool_respond(void *state, uint16_t layer,
                        const struct Focal_Event *event)
{
    (void)state;
    (void)layer;
    (void)event;
    return 0;
}

static int pool_gesture(void *context,
                        const struct Focal_Gesture *gesture) {
    (void)context;
    (void)gesture;
    return 0;
}

static void pool_cleanup(void *state)
{
    (void)state;
}

static void pool_peak_page(const void *props)
{
    const uint32_t owner_id = CLAY_ID("peak-owner").id;
    (void)props;
    FOCAL_COMPONENT(PoolProbe) {
        FOCAL_KEYED(1) pool_states[0] = FOCAL_STATE(struct pool_probe_state);
        FOCAL_KEYED(2) pool_states[1] = FOCAL_STATE(struct pool_probe_state);
    }
    if (pool_states[0]) Focal_onCleanup(pool_states[0], pool_cleanup);
    if (pool_states[1]) Focal_onCleanup(pool_states[1], pool_cleanup);
    Focal_ownRoot(pool_respond, 0);
    Focal_own(owner_id, pool_respond, 0, 0, pool_states[0]);
    for (uint32_t i = 0; i < 3; ++i)
        (void)Focal_Gesture_attach(CLAY_IDI("peak-gesture", i).id,
                                    FOCAL_GESTURE_TAP, 0, pool_gesture, 0);
    FOCAL_LAYER(((Clay_ElementId){.id = owner_id}),
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}) {}
}

static void run_state_pool_peaks(int *utest_result, void *clay,
                                 const struct Focal_LayerLayoutHooks *hooks)
{
    (void)utest_result;
    Focal_reset(ui);
    EXPECT_TRUE(Focal_init(ui, &tree, owners, clay, ELEMENTS, roots, hooks) == 0);
    Focal_setAllocator(ui, test_allocate, test_release);
    EXPECT_TRUE(Focal_frame(ui, pool_peak_page, 0, 1, 0.0));
    EXPECT_TRUE(!Focal_error(ui) && !Focal_layoutError(ui));
    EXPECT_TRUE(pool_states[0] && pool_states[1]);
    const uint32_t record_peak = Focal_Record_peak(ui);
    const uint32_t gesture_peak = Focal_GestureAttachment_peak(ui);
    const uint32_t owner_peak = Focal_Owner_peak(ui);
    printf("FocalUI pool peaks: records %u/%u, gesture attachments %u, owners %u/%u\n",
        record_peak, FOCAL_RECORDS, gesture_peak,
        owner_peak, Focal_Owner_capacity(ui));
    EXPECT_TRUE(record_peak == 2 && record_peak <= FOCAL_RECORDS);
    EXPECT_EQ(3u, gesture_peak);
    EXPECT_TRUE(owner_peak == 2 && Focal_Owner_capacity(ui) == tree.capacity);

    Focal_reset(ui);
    EXPECT_TRUE(Focal_Record_peak(ui) == record_peak &&
                Focal_GestureAttachment_peak(ui) == gesture_peak &&
                Focal_Owner_peak(ui) == owner_peak);
}


UTEST(toolkit, state_pool_peaks)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};

    ASSERT_TRUE(setup_toolkit(&hooks));
    run_state_pool_peaks(utest_result, clay_memory, &hooks);
}

/* ---- Helpers ----------------------------------------------------------- */

static uint32_t now;

/* What the last frame's draw left: FOCAL_HOST_* (animation_host.h). */
static int host_state;

/* A frame: the UI step, then the draw stepping the animation table, as the
 * runtime takes them. Nonzero while either has more to do. */
static int frame(void)
{
    const int pending = Focal_frame(ui, page, &model, model.revision, now);
    host_state = Focal_animationHostDraw(ui, &tree, now);
    return pending || (host_state & (FOCAL_HOST_DREW | FOCAL_HOST_MORE));
}

/* Frames 16 ms apart until nothing moves; the number of frames run. */
static int settle(void)
{
    int frames = 0;
    do {
        now += 16;
        ++frames;
    } while (frame() && frames < 600);
    return frames;
}

static struct Focal_LazyList *list_state(void)
{
    uint16_t index = Focal_Layer_find(&tree, CLAY_ID("rows").id);
    return index == FOCAL_LAYER_NONE ? 0 : owners[index].state;
}

static struct Focal_ScrollView *scroll_state(void)
{
    uint16_t index = Focal_Layer_find(&tree, CLAY_ID("scroll").id);
    return index == FOCAL_LAYER_NONE ? 0 : owners[index].state;
}

static int has_cell(const struct Focal_LazyList *list, uint32_t index)
{
    return Focal_Layer_find(&tree, Focal_LazyList_cellID(list->id, index)) != FOCAL_LAYER_NONE;
}

/* Every row the viewport shows has a cell at index * ROW, and no cell is
 * further than two rows outside it. */
/* Rows a list builds ahead on each side: about a screen. */
static uint32_t ahead_rows(const struct Focal_ScrollView *view)
{
    return (uint32_t)(view->viewport_length / ROW) + 1u;
}

static void expect_cells_cover_viewport(int *utest_result, const char *when)
{
    const struct Focal_LazyList *list = list_state();
    const struct Focal_ScrollView *view = scroll_state();
    uint32_t ahead = ahead_rows(view);
    float offset = view->physics.offset;
    uint32_t first = offset > 0 ? (uint32_t)(offset / ROW) : 0;
    uint32_t end = (uint32_t)ceilf((offset + view->viewport_length) / ROW);
    uint32_t r;
    (void)when;
    if (end > ROWS) end = ROWS;
    for (r = first; r < end; ++r) {
        uint16_t cell = Focal_Layer_find(&tree, Focal_LazyList_cellID(list->id, r));
        EXPECT_TRUE(cell != FOCAL_LAYER_NONE);
        if (cell != FOCAL_LAYER_NONE)
            EXPECT_TRUE(tree.layers[cell].model.frame_y == r * ROW && tree.layers[cell].model.height == ROW);
    }
    for (r = list->first_cell; r < list->first_cell + list->cell_count; ++r)
        EXPECT_TRUE(has_cell(list, r));
    EXPECT_TRUE(list->first_cell + ahead + 1 >= first &&
           list->first_cell + list->cell_count <= end + ahead + 1);
}

static int dispatch(uint8_t kind, uint8_t direction, int16_t amount)
{
    struct Focal_Event event = {0};
    event.kind = kind;
    event.direction = direction;
    event.amount = amount;
    event.time_ms = now;
    return Focal_dispatch(ui, &event);
}

struct activation_log { int down, up, activate; };

static int activation_probe(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct activation_log *log = context;
    (void)layer;
    switch (event->kind) {
    case FOCAL_ACTIVATE_DOWN: ++log->down; return 1;
    case FOCAL_ACTIVATE_UP: ++log->up; return 1;
    case FOCAL_ACTIVATE: ++log->activate; return 1;
    default: return 0;
    }
}

static void activation_page(const void *props)
{
    struct activation_log *log = (struct activation_log *)props;
    const Clay_LayoutConfig box = {.sizing = {CLAY_SIZING_FIXED(60), CLAY_SIZING_FIXED(60)}};
    FOCAL_LAYER(CLAY_ID("first"), .layout = box) {
        FOCAL_LAYER(CLAY_ID("nested control"), .layout = box) {}
    }
    FOCAL_LAYER(CLAY_ID("second"), .layout = box) {}
    Focal_own(CLAY_ID("first").id, activation_probe, 0, 0, &log[0]);
    Focal_own(CLAY_ID("second").id, activation_probe, 0, 0, &log[1]);
}

UTEST(toolkit, held_key_feedback_releases_original_layer_without_bubbling)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    struct activation_log log[2] = {0};
    ASSERT_TRUE(setup_toolkit(&hooks));
    ASSERT_TRUE(Focal_frame(ui, activation_page, log, 1, 0));

    const uint32_t child = CLAY_ID("nested control").id;
    focus_test(child, child);
    EXPECT_FALSE(dispatch(FOCAL_ACTIVATE_DOWN, 0, 0));
    EXPECT_EQ(0, log[0].down);
    EXPECT_TRUE(dispatch(FOCAL_ACTIVATE, 0, 0));
    EXPECT_EQ(1, log[0].activate);

    const uint32_t first = CLAY_ID("first").id, second = CLAY_ID("second").id;
    focus_test(first, first);
    EXPECT_TRUE(dispatch(FOCAL_ACTIVATE_DOWN, 0, 0));
    EXPECT_TRUE(Focal_eventPlaced(ui));
    EXPECT_FALSE(dispatch(FOCAL_ACTIVATE_DOWN, 0, 0));
    EXPECT_EQ(1, log[0].down);
    focus_test(second, second);
    EXPECT_TRUE(dispatch(FOCAL_ACTIVATE_UP, 0, 0));
    EXPECT_EQ(1, log[0].up);
    EXPECT_EQ(0, log[1].up);
    EXPECT_FALSE(dispatch(FOCAL_ACTIVATE_UP, 0, 0));
    EXPECT_TRUE(dispatch(FOCAL_ACTIVATE, 0, 0));
    EXPECT_EQ(1, log[1].activate);
}

static int key(uint16_t code)
{
    struct Focal_Event event = {0};
    event.kind = FOCAL_KEY;
    event.key = code;
    event.time_ms = now;
    return Focal_dispatch(ui, &event);
}

/* Touches: reports queued for the next touch frame, which the toolkit reads
 * through the input; a touch frame runs before the layout frame. 3000 input
 * counts per millisecond, as the host clock. */
static const struct Focal_GestureParams gesture_params = {
    .clock_per_ms = 3000.0f, .pan_threshold = 17.6687f, .tap_movement = 17.6687f, .tap_max_ms = 1500.0f,
    .long_press_ms = 50.0f, .long_press_slop = 17.6687f, .content_touch_delay_ms = 150.0f,
    .velocity_previous_weight = 0.8f, .velocity_limit = 20000.0f, .release_still_ms = 50.0f,
    .prediction_ms = 20.0f, .edge_width = 35.337f, .edge_threshold = 26.503f,
    .edge_corridor = 79.687f, .edge_corridor_floor = 35.337f, .edge_corridor_ms = 500.0f,
    .swipe_fraction = 0.1f, .swipe_velocity = 550.0f};
static struct Focal_TouchReport reports[8];
static unsigned int report_count, report_next;

static int read_report(void *context, struct Focal_TouchReport *out)
{
    (void)context;
    if (report_next == report_count) return 0;
    *out = reports[report_next++];
    return 1;
}

static const struct Focal_TouchInput touch_input = {read_report, 0};

static void touch(uint8_t phase, float x, float y)
{
    struct Focal_TouchReport *r = &reports[report_count++];
    r->time = (uint32_t)(now * 3000u);
    r->time_ms = now;
    r->x = x;
    r->y = y;
    r->finger = 0;
    r->phase = phase;
    r->timed = 1;
}

/* The queued reports as one touch event. */
static void dispatch_touches(void)
{
    struct Focal_TouchFrame touches = {&touch_input, &gesture_params, now * 3000u,
                                         now, 0};
    struct Focal_Event event = {0};
    event.kind = FOCAL_TOUCHES;
    event.time_ms = now;
    event.touches = &touches;
    (void)Focal_dispatch(ui, &event);
    report_count = report_next = 0;
}

/* One touch frame with the queued reports, then the layout frame. */
static void touch_frame(void)
{
    dispatch_touches();
    frame();
}

/* A tap in place, 50 ms long. */
static void tap(float x, float y)
{
    touch(FOCAL_TOUCH_BEGAN, x, y);
    touch_frame();
    now += 50;
    touch(FOCAL_TOUCH_ENDED, x, y);
    touch_frame();
}

/* ---- Checks ------------------------------------------------------------ */

UTEST(toolkit, page_scroll_and_state)
{
    struct Focal_LayerLayoutHooks hooks = {Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    const struct Focal_LazyList *list;
    const struct Focal_ScrollView *view;
    uint16_t title;
    int layouts, frames;
    float x, y;

    ASSERT_TRUE(setup_toolkit(&hooks));
    /* First frame: the page and every visible cell; prefetch waits. */
    EXPECT_TRUE(frame());
    EXPECT_TRUE(!Focal_error(ui));
    list = list_state();
    view = scroll_state();
    ASSERT_TRUE(list && view);
    EXPECT_TRUE(view->viewport_length == HEIGHT - TITLE);
    EXPECT_TRUE(view->content_length == ROWS * ROW);
    EXPECT_TRUE(model.row_layouts == 11);
    EXPECT_TRUE(list->first_cell == 0 && list->cell_count == 11);
    EXPECT_TRUE(Focal_focusLayer(ui) == CLAY_ID("rows").id);

    expect_cells_cover_viewport(utest_result, "first frame before prefetch");
    EXPECT_TRUE(Focal_placementPendingNextFrame(ui) && !Focal_placementPending(ui));
    now += 16;
    EXPECT_TRUE(frame());
    EXPECT_TRUE(model.row_layouts == 12);
    /* Each row built ahead asks for the next frame's placement. */
    EXPECT_TRUE(Focal_placementPendingNextFrame(ui) && !Focal_placementPending(ui));

    /* Following frames build a screen ahead, a row each; then an idle
     * frame does nothing. */
    uint32_t ahead = ahead_rows(view);
    for (uint32_t i = 1; i < ahead; ++i) {
        now += 16;
        EXPECT_TRUE(frame());
    }
    EXPECT_TRUE(model.row_layouts == (int)(11 + ahead));
    now += 16;
    EXPECT_TRUE(!frame());
    EXPECT_TRUE(model.row_layouts == (int)(11 + ahead));

    /* Keys move focus and reveal it; motion lays out only entering rows. */
    for (int i = 0; i < 15; ++i) {
        now += 50;
        EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0));
        frame();
    }
    frames = settle();
    EXPECT_TRUE(list->focused == 16 && model.focus_moves == 15);
    EXPECT_TRUE(frames < 200);
    /* The indicator holds for a second, then fades, as on iOS: one flight
     * of its opacity. Nothing changes through the hold, so it asks for no
     * frame and runs no UI step: the draw wakes at the fade's start. */
    {
        uint32_t again = 0;
        double fade;
        const uint16_t indicator = Focal_Layer_find(&tree, view->indicator_id);
        EXPECT_TRUE(indicator != FOCAL_LAYER_NONE && tree.layers[indicator].model.opacity == 1.0f);
        EXPECT_TRUE(!Focal_pending(ui) && !Focal_motionTime(ui, &again));
        EXPECT_TRUE(host_state == FOCAL_HOST_WAITING);
        fade = Focal_animationHostWakeMs;
        EXPECT_TRUE(fade - now > 900.0 && fade - now <= 1001.0);
        now = (uint32_t)fade - 1u;
        EXPECT_TRUE(!frame());
        EXPECT_TRUE(tree.layers[indicator].model.opacity == 1.0f);
        EXPECT_TRUE(host_state == FOCAL_HOST_WAITING && Focal_animationHostWakeMs == fade);
        now = (uint32_t)fade + 16u;
        EXPECT_TRUE(frame() && !Focal_pending(ui));
        EXPECT_TRUE(tree.layers[indicator].model.opacity < 1.0f);
        frames = settle();
        EXPECT_TRUE(frames > 8 && frames < 24);
        EXPECT_TRUE(tree.layers[indicator].model.opacity == 0.0f);
        EXPECT_TRUE(!Focal_pending(ui) && !Focal_motionTime(ui, &again) && !host_state);
    }
    EXPECT_TRUE(view->physics.offset >= 18 * ROW - view->viewport_length - 0.5f);
    EXPECT_TRUE(model.row_layouts <= (int)(11 + ahead + 8));
    expect_cells_cover_viewport(utest_result, "after keys");
    {
        uint16_t bar = Focal_Layer_find(&tree, Focal_LazyList_decorationID(list->id));
        EXPECT_TRUE(bar != FOCAL_LAYER_NONE && tree.layers[bar].model.frame_y == 16 * ROW);
        EXPECT_TRUE(model.bar_layouts == 1);
        EXPECT_TRUE(bar != FOCAL_LAYER_NONE &&
               tree.layers[Focal_Layer_find(&tree, CLAY_ID("rows").id)].model.first_child == bar);
    }

    /* A decoration's content can change while focus and size stay put. */
    ++model.bar_revision;
    ++model.revision;
    frame();
    EXPECT_TRUE(model.bar_layouts == 2);
    frame();
    EXPECT_TRUE(model.bar_layouts == 2);

    EXPECT_TRUE(model.first_visible == (uint32_t)(view->physics.offset / ROW));

    /* A tap on the focused row 16 selects it; a tap on row 17 only focuses. */
    y = TITLE + 16 * ROW - view->physics.offset + ROW / 2;
    tap(100, y);
    EXPECT_TRUE(model.selected == 16 && list->focused == 16);
    tap(100, y + ROW);
    EXPECT_TRUE(model.selected == 16 && list->focused == 17);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == 16);
    title = Focal_Layer_find(&tree, 1);
    (void)title;
    model.selected = -1;
    tap(100, TITLE / 2);
    EXPECT_TRUE(model.selected == -1 && list->focused == 16);
    EXPECT_TRUE(dispatch(FOCAL_ACTIVATE, 0, 0) && model.selected == 16);
    /* App keys pass the focused list on to the root, which answers. */
    model.root_events = 0;
    EXPECT_TRUE(key(1) && model.root_events == 1);
    EXPECT_TRUE(!key(2) && model.root_events == 2);
    settle();

    /* A drag and a fling scroll; cells follow the window. */
    x = 300;
    y = 300;
    {
        float before = view->physics.offset;
        touch(FOCAL_TOUCH_BEGAN, x, y);
        touch_frame();
        EXPECT_TRUE(touch_down_test());
        for (int step = 1; step <= 6; ++step) {
            now += 16;
            touch(FOCAL_TOUCH_MOVED, x, y - 40 * step);
            touch_frame();
        }
        EXPECT_TRUE(view->physics.offset > before + 150);
        now += 16;
        touch(FOCAL_TOUCH_ENDED, x, y - 240);
        touch_frame();
        EXPECT_TRUE(!touch_down_test());
        frames = settle();
        EXPECT_TRUE(frames < 400);
        EXPECT_TRUE(view->physics.offset > before + 600);
        expect_cells_cover_viewport(utest_result, "after fling");
    }

    /* A model change lays out the visible cells again; a revision alone does
     * not. */
    layouts = model.row_layouts;
    ++model.revision;
    now += 16;
    frame();
    settle();
    EXPECT_TRUE(model.row_layouts == layouts);
    ++model.values_revision;
    ++model.revision;
    now += 16;
    frame();
    {
        uint32_t first = (uint32_t)(view->physics.offset / ROW);
        uint32_t end = (uint32_t)ceilf((view->physics.offset + view->viewport_length) / ROW);
        EXPECT_TRUE(model.row_layouts - layouts == (int)(end - first));
        for (uint32_t r = first; r < end; ++r) {
            uint16_t cell = Focal_Layer_find(&tree, Focal_LazyList_cellID(list->id, r));
            /* A hosted cell's memo key is its revision. */
            EXPECT_TRUE(cell != FOCAL_LAYER_NONE &&
                        roots[cell].revision == row_key(&model, r));
        }
        EXPECT_TRUE(Focal_placementPendingNextFrame(ui) && !Focal_placementPending(ui));
        const unsigned int first_row_checks = row_key_calls[first];
        const int visible_layouts = model.row_layouts;
        now += 16;
        frame();
        EXPECT_TRUE(row_key_calls[first] == first_row_checks);
        EXPECT_TRUE(model.row_layouts > visible_layouts);
    }
    settle();
    EXPECT_TRUE(model.row_layouts - layouts >= 11 &&
           model.row_layouts - layouts <= (int)(11 + 2 * ahead + 4));
    expect_cells_cover_viewport(utest_result, "after model change");
    {
        /* A list kept unplaced under another page holds its visible cells. */
        struct Focal_LazyList *trimmed = (struct Focal_LazyList *)list_state();
        uint32_t first = (uint32_t)(view->physics.offset / ROW);
        uint32_t end = (uint32_t)ceilf((view->physics.offset + view->viewport_length) / ROW);
        trim_test(trimmed);
        EXPECT_TRUE(trimmed->first_cell == first && trimmed->cell_count == end - first);
        EXPECT_TRUE(!has_cell(trimmed, first ? first - 1 : end) && has_cell(trimmed, first));
        expect_cells_cover_viewport(utest_result, "after trim");
    }

    /* A hidden indicator cannot keep scheduling invisible fade frames after
     * the content stops. Visible indicators above still run their fade. */
    scroll_style.indicator_width = 0;
    ++model.revision;
    now += 16;
    frame();
    list_focus_test( (struct Focal_LazyList *)list, ROWS - 1, now);
    for (int i = 0; i < 1000 && Focal_ScrollPhysics_moving(&view->physics); ++i) {
        now += 16;
        frame();
    }
    now += 16;
    frame();
    {
        /* At rest the indicator holds and fades on its own flight. */
        struct Focal_Flight fade;
        EXPECT_TRUE(Focal_ScrollPhysics_indicatorFlight(&view->physics, &fade));
    }
    EXPECT_TRUE(Focal_Layer_find(&tree, view->indicator_id) == FOCAL_LAYER_NONE);
    EXPECT_TRUE(!Focal_pending(ui));
    scroll_style.indicator_width = 5;
    ++model.revision;
    frame();
    settle();

    /* Up from the first row wraps to the last; the bar shows focus loss. */
    list_focus_test( (struct Focal_LazyList *)list, 0, now);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == ROWS - 1);
    settle();
    expect_cells_cover_viewport(utest_result, "after wrap");
    layouts = model.bar_layouts;
    focus_test( 1, 0);
    now += 16;
    frame();
    EXPECT_TRUE(model.bar_layouts == layouts + 1);

    /* A covered page keeps its scroll/list state while a new page reuses
     * the component IDs. Canceling returns the original focused row. */
    uint16_t subtree = Focal_Layer_find(&tree, CLAY_ID("scroll").id);
    EXPECT_TRUE(subtree != FOCAL_LAYER_NONE);
    Focal_suspendSubtree(ui, subtree, 0x76543210u);
    Focal_resumeSubtree(ui, 0x76543210u);
    EXPECT_TRUE(rows_state == list &&
           list->focused == ROWS - 1);

    /* Dropping the list reclaims its layers and its components' state. */
    model.show_list = 0;
    ++model.revision;
    now += 16;
    frame();
    EXPECT_TRUE(Focal_Layer_find(&tree, CLAY_ID("rows").id) == FOCAL_LAYER_NONE);
    EXPECT_TRUE(rows_state == 0);
    model.root_events = 0;
    EXPECT_TRUE(!dispatch(FOCAL_MOVE, FOCAL_DOWN, 0) && model.root_events == 1);
    EXPECT_TRUE(key(1));
    EXPECT_TRUE(!Focal_error(ui));

    /* A list dropped while it holds focus leaves nothing focused, so the
     * next list to be declared takes focus and the keys. */
    model.show_list = 1;
    ++model.revision;
    now += 16;
    frame();
    focus_test(CLAY_ID("rows").id, CLAY_ID("rows").id);
    model.show_list = 0;
    ++model.revision;
    now += 16;
    frame();
    EXPECT_TRUE(Focal_focusLayer(ui) == 0 && Focal_focusElement(ui) == 0);
    model.show_list = 1;
    ++model.revision;
    now += 16;
    frame();
    EXPECT_TRUE(Focal_focusLayer(ui) == CLAY_ID("rows").id);
    EXPECT_TRUE(!Focal_error(ui));
}

static void jump_scroll(void *context)
{
    const float *offset = context;
    Focal_ScrollView_scrollToID(CLAY_ID("scroll").id, *offset, 1, now);
}

UTEST(toolkit, immediate_scroll_lays_out_no_gap)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};

    model = (struct model){.show_list = 1, .revision = 1, .selected = -1};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    settle();
    const struct Focal_LazyList *list = list_state();
    ASSERT_TRUE(list && list->first_cell == 0);
    const uint32_t first = list->cell_count + 3u;
    float offset = first * ROW;
    const int layouts = model.row_layouts;
    now += 16;
    Focal_step(ui, jump_scroll, &offset);
    EXPECT_TRUE(frame());
    EXPECT_TRUE(model.row_layouts - layouts == 11);
    EXPECT_TRUE(list->first_cell == first && list->cell_count == 11);
    expect_cells_cover_viewport(utest_result, "after an immediate jump");
    EXPECT_TRUE(Focal_placementPendingNextFrame(ui));
    Focal_reset(ui);
}

/* The focus decoration goes with the focused row: a list left without one
 * draws none, and one that has rows again draws it again. */
UTEST(toolkit, no_focused_row_no_decoration)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    const uint32_t bar = Focal_LazyList_decorationID(CLAY_ID("rows").id);

    model = (struct model){.show_list = 1, .revision = 1, .selected = -1};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    settle();
    EXPECT_NE(FOCAL_LAYER_NONE, Focal_Layer_find(&tree, bar));

    /* The app asks for a row where none can take focus. */
    model.tail = ROWS;
    model.focus.index = 3;
    ++model.focus.serial;
    ++model.revision;
    settle();
    EXPECT_EQ(FOCAL_LAZY_NO_FOCUS, list_state()->focused);
    EXPECT_EQ(FOCAL_LAYER_NONE, Focal_Layer_find(&tree, bar));

    model.tail = 0;
    ++model.focus.serial;
    ++model.revision;
    settle();
    EXPECT_EQ(3u, list_state()->focused);
    EXPECT_NE(FOCAL_LAYER_NONE, Focal_Layer_find(&tree, bar));

    /* The list empties. */
    model.fewer = ROWS;
    ++model.revision;
    settle();
    EXPECT_EQ(FOCAL_LAYER_NONE, Focal_Layer_find(&tree, bar));
    EXPECT_EQ(0, Focal_error(ui));
    Focal_reset(ui);
}

/* The focused row and its page: the view shows rows first..end - 1 whole,
 * and nothing past them. A list that glides keeps the rows around it too. */
static void expect_page(int *utest_result, uint32_t focused, uint32_t first, uint32_t end)
{
    const struct Focal_LazyList *list = list_state();
    const struct Focal_ScrollView *view = scroll_state();
    EXPECT_EQ(focused, list->focused);
    EXPECT_TRUE(view->physics.offset == first * ROW && !Focal_ScrollPhysics_moving(&view->physics));
    if (!model.glides) {
        EXPECT_TRUE(list->first_cell == first && list->cell_count == end - first);
    } else {
        EXPECT_TRUE(list->first_cell <= first && list->first_cell + list->cell_count >= end);
    }
    EXPECT_TRUE(end * ROW <= first * ROW + view->viewport_length);
}

static void move_to(uint32_t row, uint8_t direction)
{
    for (int i = 0; i < (int)ROWS && list_state()->focused != row; ++i) {
        now += 50;
        dispatch(FOCAL_MOVE, direction, 0);
        frame();
    }
}

/* Drag the list by `distance` (up scrolls down), let it rest. */
static void drag_list(float distance)
{
    now += 200;
    touch(FOCAL_TOUCH_BEGAN, 300, 250);
    touch_frame();
    for (int step = 1; step <= 8; ++step) {
        now += 16;
        touch(FOCAL_TOUCH_MOVED, 300, 250 - distance * step / 8);
        touch_frame();
    }
    now += 200; /* held still: no fling */
    touch(FOCAL_TOUCH_MOVED, 300, 250 - distance);
    touch_frame();
    now += 200;
    touch(FOCAL_TOUCH_ENDED, 300, 250 - distance);
    touch_frame();
    settle();
}

/* After a finger scrolled the focused row away, the first key takes focus to
 * the nearest row wholly on screen, and the view stays where it was left. */
UTEST(toolkit, first_key_after_a_pan_focuses_a_row_on_screen)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    const uint8_t kinds[] = {FOCAL_MOVE, FOCAL_ADJUST, FOCAL_ACTIVATE};

    for (int k = 0; k < 3; ++k) {
        model = (struct model){.show_list = 1, .revision = 1, .selected = -1, .keys_resume = 1};
        now = 0;
        ASSERT_TRUE(setup_toolkit(&hooks));
        settle();
        const struct Focal_LazyList *list = list_state();
        const struct Focal_ScrollView *view = scroll_state();
        drag_list(230);
        const float down = view->physics.offset;
        ASSERT_TRUE(down > 2 * ROW);
        EXPECT_EQ(0u, list->focused);
        EXPECT_TRUE(dispatch(kinds[k], kinds[k] == FOCAL_MOVE ? FOCAL_DOWN : 0,
                             kinds[k] == FOCAL_ADJUST ? 1 : 0));
        frame();
        settle();
        uint32_t top = (uint32_t)ceilf((down - 0.5f) / ROW);
        if (top == DISABLED_ROW) ++top;
        EXPECT_EQ(top, list->focused);
        EXPECT_EQ(-1, model.selected);
        EXPECT_NEAR(down, view->physics.offset, 0.01f);
        /* The next key is an ordinary step. */
        now += 50;
        EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0));
        EXPECT_EQ(top + 1u == DISABLED_ROW ? top + 2u : top + 1u, list->focused);
        settle();
        Focal_reset(ui);
    }

    /* Scrolled the other way, the row at the bottom is the nearest. */
    model = (struct model){.show_list = 1, .revision = 1, .selected = -1, .keys_resume = 1};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    settle();
    const struct Focal_LazyList *list = list_state();
    const struct Focal_ScrollView *view = scroll_state();
    move_to(40, FOCAL_DOWN);
    settle();
    drag_list(-230);
    drag_list(-230);
    drag_list(-230);
    const float up = view->physics.offset;
    ASSERT_TRUE(up + view->viewport_length < 40 * ROW);
    EXPECT_EQ(40u, list->focused);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0));
    settle();
    EXPECT_EQ((uint32_t)((up + view->viewport_length + 0.5f) / ROW) - 1u, list->focused);
    EXPECT_NEAR(up, view->physics.offset, 0.01f);

    /* A row still on screen keeps the focus: the key is an ordinary step. */
    const uint32_t kept = list->focused;
    drag_list(60);
    now += 50;
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0));
    EXPECT_EQ(kept - 1u, list->focused);
    settle();

    /* A key that leaves the rows ends the finger's hold on them, and the
     * next key among them still starts from what is on screen. */
    drag_list(-230);
    const float left = view->physics.offset;
    EXPECT_EQ(FOCAL_PAN_FINGER, view->pan_pending);
    (void)dispatch(FOCAL_MOVE, FOCAL_LEFT, 0);
    EXPECT_EQ(FOCAL_PAN_KEY, view->pan_pending);
    EXPECT_NEAR(left, view->physics.offset, 0.01f);
    if (!Focal_focused(list->id)) Focal_focus(list->id, list->id);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0));
    EXPECT_NEAR(left, view->physics.offset, 0.01f);
    EXPECT_TRUE(list->focused * ROW < left + view->viewport_length);
    settle();
    Focal_reset(ui);
}

/* MENU ANIMATIONS OFF; list_glide_check.c has the glide between pages. */
UTEST(toolkit, paged_list_shows_whole_pages_at_once)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};

    /* 440 px pages of 40 px rows hold 11 rows. Row 21 cannot take focus, as
     * a heading cannot: it opens the next page instead of closing its own. */
    model = (struct model){.show_list = 1, .revision = 1, .selected = -1, .paged = 1, .heading = 22};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_setReducedMotion(ui, 1);
    settle();
    expect_page(utest_result, 0, 0, 11);
    /* The last page starts at its own first row: the content reaches past
     * the rows to fill it. */
    EXPECT_TRUE(scroll_state()->content_length == 98 * ROW + scroll_state()->viewport_length);

    /* Within a page nothing moves; past it the next page shows at once. */
    move_to(10, FOCAL_DOWN);
    expect_page(utest_result, 10, 0, 11);
    now += 50;
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0));
    frame();
    expect_page(utest_result, 11, 11, 21);
    move_to(20, FOCAL_DOWN);
    now += 50;
    dispatch(FOCAL_MOVE, FOCAL_DOWN, 0);
    frame();
    expect_page(utest_result, 22, 21, 32);
    EXPECT_TRUE(dispatch(FOCAL_ADJUST, 0, -1));
    frame();
    expect_page(utest_result, 20, 11, 21);

    /* Past either end the other end's page shows at once. */
    move_to(0, FOCAL_UP);
    expect_page(utest_result, 0, 0, 11);
    now += 50;
    dispatch(FOCAL_MOVE, FOCAL_UP, 0);
    frame();
    expect_page(utest_result, 99, 98, 100);
    now += 50;
    dispatch(FOCAL_MOVE, FOCAL_DOWN, 0);
    frame();
    expect_page(utest_result, 0, 0, 11);
    model.paged = 0;
    model.heading = 0;
    Focal_reset(ui);
}

UTEST(toolkit, paged_list_shows_rows_at_its_end_that_take_no_focus)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};

    /* Pages of 11 rows; the last three rows cannot take focus (a heading and
     * its INFO rows). They would open a page of their own at row 99 that no
     * focus reaches: the last page ends with them, from row 89, and the last
     * row that takes focus, 96, shows it. Rows 88 to 95 keep the page they
     * had, which ends before them (a page never ends on rows that take no
     * focus). */
    model = (struct model){.show_list = 1, .revision = 1, .selected = -1, .paged = 1, .tail = 3};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_setReducedMotion(ui, 1);
    settle();
    expect_page(utest_result, 0, 0, 11);
    move_to(96, FOCAL_UP);
    expect_page(utest_result, 96, 89, 100);
    move_to(95, FOCAL_UP);
    expect_page(utest_result, 95, 88, 97);
    move_to(88, FOCAL_UP);
    expect_page(utest_result, 88, 88, 97);
    move_to(96, FOCAL_DOWN);
    expect_page(utest_result, 96, 89, 100);
    model.paged = 0;
    model.tail = 0;
    Focal_reset(ui);
}

/* The eye sensor moves an open menu to a display of another height and back.
 * The page that holds the focused row starts at the top of both, without a
 * key: the body's own screens (.screen) and pages that follow the viewport,
 * with the glide and without. A list that already waits to be placed, for the
 * rows it builds ahead or for a key, still follows its view's new length. */
UTEST(toolkit, paged_list_keeps_its_page_at_the_top_of_another_display)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    static const uint32_t screens[] = {7, 0}, focuses[] = {99, 50, 0};

    for (uint32_t run = 0; run < 4; ++run) {
        const uint32_t kind = run & 1;
        /* The LCD first: three rows shorter than the viewfinder. */
        model = (struct model){.show_list = 1, .revision = 1, .selected = -1, .paged = 1,
                               .screen = screens[kind], .shorter = 3 * ROW, .list_revision = 7,
                               .glides = run < 2};
        now = 0;
        ASSERT_TRUE(setup_toolkit(&hooks));
        Focal_setReducedMotion(ui, !model.glides);
        settle();
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t focused = focuses[i];
            list_focus_test((struct Focal_LazyList *)list_state(), focused, now);
            settle();
            for (uint32_t turn = 0; turn < 4; ++turn) {
                const uint32_t held = screens[kind] ? screens[kind] : turn & 1 ? 8 : 11;
                const uint32_t first = focused - focused % held;
                model.shorter = turn & 1 ? 3 * ROW : 0;
                ++model.revision;
                now += 16;
                frame();
                if (turn & 2) list_focus_test((struct Focal_LazyList *)list_state(), focused, now);
                settle();
                expect_page(utest_result, focused, first,
                            first + held < ROWS ? first + held : ROWS);
            }
        }
        Focal_reset(ui);
    }
    model.paged = 0;
    model.screen = 0;
    model.shorter = 0;
    model.glides = 0;
}

/* A paged list shown in a new scroll view (a tab of the X-E5's menu) is
 * declared before the view has a viewport. With the body's screens filling
 * the viewport (11 rows of 40 px in 440 px) its first frame already has the
 * length through its last page, so the scroll indicator is right at once and
 * no second pass follows to draw a second frame. Screens that do not fill
 * it (7 rows) are laid out again for the viewport, as before. */
UTEST(toolkit, paged_list_in_a_new_view_takes_its_length_in_one_pass)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    static const uint32_t screens[] = {11, 7}, last_breaks[] = {99, 98};

    for (uint32_t kind = 0; kind < 2; ++kind) {
        model = (struct model){.revision = 1, .selected = -1, .paged = 1,
                               .screen = screens[kind], .list_revision = 7};
        now = 0;
        ASSERT_TRUE(setup_toolkit(&hooks));
        /* The X-E5's menu changes in one step (Focalized_reduceMotion): no
         * rows are built ahead, one layout pass each frame. */
        Focal_setReducedMotion(ui, 1);
        settle();
        EXPECT_TRUE(scroll_state() == 0);
        model.show_list = 1;
        ++model.revision;
        now += 16;
        const uint32_t before = Focal_layoutPasses(ui);
        (void)frame();
        const uint32_t first = Focal_layoutPasses(ui);
        const struct Focal_ScrollView *view = scroll_state();
        ASSERT_TRUE(view != 0);
        EXPECT_TRUE(view->viewport_length == 11 * ROW);
        const float full = last_breaks[kind] * ROW + view->viewport_length;
        EXPECT_TRUE(first > before);
        if (kind == 0) {
            EXPECT_TRUE(view->content_length == full);
            EXPECT_TRUE(list_state()->paged_viewport == view->viewport_length);
        }
        settle();
        EXPECT_TRUE(scroll_state()->content_length == full);
        if (kind == 0) EXPECT_EQ(first, Focal_layoutPasses(ui));
        else EXPECT_TRUE(Focal_layoutPasses(ui) > first);
        expect_page(utest_result, 0, 0, screens[kind]);
        Focal_reset(ui);
    }
    model.paged = 0;
    model.screen = 0;
}

static unsigned int key_calls(void)
{
    unsigned int calls = 0;
    for (uint32_t r = 0; r < ROWS; ++r) calls += row_key_calls[r];
    return calls;
}

UTEST(toolkit, unchanged_revision_keeps_keys)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    model = (struct model){.show_list = 1, .revision = 1, .selected = -1, .list_revision = 7};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    settle();
    const struct Focal_ScrollView *view = scroll_state();
    const uint32_t visible = (uint32_t)ceilf(view->viewport_length / ROW);

    /* Declared again unchanged: no key is asked for and no cell is laid out. */
    const unsigned int calls = key_calls();
    const int layouts = model.row_layouts;
    ++model.revision;
    now += 16;
    frame();
    settle();
    EXPECT_EQ(calls, key_calls());
    EXPECT_EQ(layouts, model.row_layouts);
    expect_cells_cover_viewport(utest_result, "unchanged revision");

    /* The check counts the visible keys that changed under it. */
    Focal_LazyList_checkKeys = 1;
    Focal_LazyList_staleKeys = 0;
    ++model.values_revision;
    ++model.revision;
    now += 16;
    frame();
    settle();
    EXPECT_EQ(visible, Focal_LazyList_staleKeys);
    Focal_LazyList_checkKeys = 0;

    /* A new revision asks again and lays the changed rows out. */
    ++model.list_revision;
    ++model.revision;
    now += 16;
    frame();
    settle();
    EXPECT_TRUE(model.row_layouts - layouts >= (int)visible);
    for (uint32_t r = 0; r < visible; ++r) {
        uint16_t cell = Focal_Layer_find(&tree, Focal_LazyList_cellID(list_state()->id, r));
        EXPECT_TRUE(cell != FOCAL_LAYER_NONE && roots[cell].revision == row_key(&model, r));
    }
    model.list_revision = 0;
    Focal_reset(ui);
}

static void wait_scoped(void *context) { (void)context; Focal_waitForLayout(); }

/* Keys that wait for a layout fill a fixed table; past it, a dial turn adds
 * to the newest waiting turn of its dial and any other key is dropped,
 * counted and still taken: it is this UI's, not what is under it (#3001). */
UTEST(toolkit, full_waiting_keys_are_dropped_not_given_away)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    struct Focal_Event turn = {.kind = FOCAL_ADJUST, .dial = FOCAL_DIAL_REAR, .amount = 1};
    model = (struct model){.show_list = 1, .revision = 1, .selected = -1};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    settle();
    Focal_step(ui, wait_scoped, 0);
    for (unsigned int i = 0; i + 1u < FOCAL_WAITING_EVENTS; ++i)
        EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0));
    const unsigned int dropped = Focal_droppedEvents(ui);
    for (unsigned int i = 0; i < 3u; ++i) EXPECT_TRUE(Focal_dispatch(ui, &turn));
    EXPECT_EQ(dropped, Focal_droppedEvents(ui));
    turn.dial = FOCAL_DIAL_FRONT;
    EXPECT_TRUE(Focal_dispatch(ui, &turn));
    for (unsigned int i = 0; i < 6u; ++i) EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0));
    EXPECT_TRUE(dispatch(FOCAL_BACK, 0, 0));
    EXPECT_EQ(dropped + 8u, Focal_droppedEvents(ui));
    now += 16;
    frame();
    settle();
    Focal_reset(ui);
}

UTEST(toolkit, unchanged_revision_keeps_a_paged_list)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    model = (struct model){.show_list = 1, .revision = 1, .selected = -1, .paged = 1, .list_revision = 7};
    now = 0;
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_setReducedMotion(ui, 1);
    settle();
    move_to(15, FOCAL_DOWN);
    settle();
    expect_page(utest_result, 15, 11, 22);

    /* Declared again unchanged: no key is asked for and the page stays. */
    const unsigned int calls = key_calls();
    ++model.revision;
    now += 16;
    frame();
    settle();
    EXPECT_EQ(calls, key_calls());
    expect_page(utest_result, 15, 11, 22);
    model.paged = 0;
    model.list_revision = 0;
    Focal_reset(ui);
}

UTEST(toolkit, init_does_not_leave_ambient_context)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_step(ui, empty_step, 0);
    ASSERT_TRUE(!Focal_error(ui));
    free(clay_memory);
    clay_memory = 0;
}

static int setup_toolkit(const struct Focal_LayerLayoutHooks *hooks)
{
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    root_layer = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root_layer, 0, 0, WIDTH, HEIGHT);
    if (!make_ui()) return 0;
    if (Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, hooks) != 0)
        return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    return 1;
}

static int content_root_layouts, content_layouts[2], content_values[2];
static char content_theme;
static const struct Focal_Theme *content_themes[2];
static void content_body(const void *context)
{
    const int *value = context;
    const int index = value == &content_values[1];
    ++content_layouts[index];
    content_themes[index] = Focal_theme();
    CLAY(CLAY_ID("content"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(40), CLAY_SIZING_FIXED(40)}},
        .backgroundColor = {(float)*value, 0, 0, 255},
    }) {}
}
static void content_page(const void *props)
{
    (void)props;
    ++content_root_layouts;
    FOCAL_THEME((const struct Focal_Theme *)&content_theme) {
        for (unsigned int i = 0; i < 2; ++i)
            Focal_Content(CLAY_IDI("independent-content", i), content_body, &content_values[i],
                (Clay_ElementDeclaration){.layout = {
                    .sizing = {CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(100)}}});
    }
}
static void content_refresh(void *context)
{
    (void)context;
    Focal_Content_refresh(CLAY_IDI("independent-content", 0).id);
}

UTEST(toolkit, content_refresh_reads_live_data_without_declaring_its_parent_or_sibling)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    content_root_layouts = content_layouts[0] = content_layouts[1] = 0;
    content_values[0] = content_values[1] = 10;
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_frame(ui, content_page, 0, 1, 0);
    EXPECT_EQ(1, content_root_layouts);
    EXPECT_EQ(1, content_layouts[0]);
    EXPECT_EQ(1, content_layouts[1]);
    EXPECT_TRUE(content_themes[0] == (const struct Focal_Theme *)&content_theme);
    EXPECT_TRUE(content_themes[1] == (const struct Focal_Theme *)&content_theme);
    content_values[0] = 20;
    Focal_step(ui, content_refresh, 0);
    Focal_frame(ui, content_page, 0, 1, 16);
    EXPECT_FALSE(Focal_error(ui));
    EXPECT_EQ(1, content_root_layouts);
    EXPECT_EQ(2, content_layouts[0]);
    EXPECT_EQ(1, content_layouts[1]);
    EXPECT_TRUE(content_themes[0] == (const struct Focal_Theme *)&content_theme);
    Focal_reset(ui);
}

static int glyph_estimates, glyphs_cold, glyph_root_layouts, glyph_cell_layouts[3];
static int glyph_keep_cells;
static int glyph_estimated(void *context) { (void)context; return glyph_estimates; }
static Clay_Dimensions glyph_measure(Clay_StringSlice value, Clay_TextElementConfig *config,
                                      void *context)
{
    (void)context;
    const int cold = value.length == 4 && !memcmp(value.chars, "Cold", 4);
    if (cold && glyphs_cold) ++glyph_estimates;
    return (Clay_Dimensions){cold && glyphs_cold ? 20 : 40, config->fontSize};
}
static void glyph_cell(const void *props)
{
    const struct Focal_LazyRow *cell = props;
    ++glyph_cell_layouts[cell->index];
    Clay_String label = cell->index == 1 ? CLAY_STRING("Cold") : CLAY_STRING("Warm");
    CLAY_TEXT(label, CLAY_TEXT_CONFIG({.fontSize = 12}));
}
static void glyph_page(const void *props)
{
    (void)props;
    ++glyph_root_layouts;
    Focal_LazyList(CLAY_ID("glyph-rows"), &(struct Focal_LazyListProps){
        .count = 3, .row_length = row_height, .row = glyph_cell});
}
static void glyph_inline(const void *props)
{
    (void)props;
    ++glyph_root_layouts;
    CLAY_TEXT(CLAY_STRING("Cold"), CLAY_TEXT_CONFIG({.fontSize = 12}));
}

/* A cell that draws its text inside an inline layer of its own. */
static void glyph_inline_cell(const void *props)
{
    const struct Focal_LazyRow *cell = props;
    ++glyph_cell_layouts[cell->index];
    Clay_String label = cell->index == 1 ? CLAY_STRING("Cold") : CLAY_STRING("Warm");
    FOCAL_KEYED(cell->index) FOCAL_LAYER(CLAY_IDI("cell-body", cell->index), .layout = {
        .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}) {
        CLAY_TEXT(label, CLAY_TEXT_CONFIG({.fontSize = 12}));
    }
}

/* The rows of a scrolled list: a cell already on screen and already placed
 * keeps its content unless its layout is invalidated. */
static void glyph_scrolled_page(const void *props)
{
    (void)props;
    ++glyph_root_layouts;
    FOCAL_SCROLL_VIEW(CLAY_ID("glyph-scroll"), &scroll_style,
                       .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
        Focal_LazyList(CLAY_ID("glyph-rows"), &(struct Focal_LazyListProps){
            .count = 3, .row_length = row_height, .row = glyph_keep_cells ?
                glyph_inline_cell : glyph_cell});
    }
}

UTEST(toolkit, arriving_metrics_remeasure_only_the_estimated_hosted_cell)
{
    struct Focal_LayerLayoutHooks hooks = {.measure = glyph_measure, .estimated = glyph_estimated};
    glyph_estimates = glyph_root_layouts = 0;
    glyphs_cold = 1;
    memset(glyph_cell_layouts, 0, sizeof glyph_cell_layouts);
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_frame(ui, glyph_page, 0, 1, 0);
    Focal_frame(ui, glyph_page, 0, 1, 16);
    ASSERT_EQ(1, glyph_root_layouts);
    for (int i = 0; i < 3; ++i) ASSERT_EQ(1, glyph_cell_layouts[i]);
    glyphs_cold = glyph_estimates = 0;
    Focal_invalidateMeasurements(ui);
    Focal_frame(ui, glyph_page, 0, 1, 32);
    EXPECT_FALSE(Focal_error(ui));
    EXPECT_EQ(1, glyph_root_layouts);
    EXPECT_EQ(1, glyph_cell_layouts[0]);
    EXPECT_EQ(2, glyph_cell_layouts[1]);
    EXPECT_EQ(1, glyph_cell_layouts[2]);
    Focal_reset(ui);
}

UTEST(toolkit, arriving_metrics_relayout_an_estimated_cell_already_on_screen)
{
    struct Focal_LayerLayoutHooks hooks = {.measure = glyph_measure, .estimated = glyph_estimated};
    glyph_estimates = glyph_root_layouts = 0;
    glyphs_cold = 1;
    glyph_keep_cells = 0;
    memset(glyph_cell_layouts, 0, sizeof glyph_cell_layouts);
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_frame(ui, glyph_scrolled_page, 0, 1, 0);
    ASSERT_EQ(1, glyph_root_layouts);
    for (int i = 0; i < 3; ++i) ASSERT_EQ(1, glyph_cell_layouts[i]);
    glyphs_cold = glyph_estimates = 0;
    Focal_invalidateMeasurements(ui);
    Focal_frame(ui, glyph_scrolled_page, 0, 1, 16);
    EXPECT_FALSE(Focal_error(ui));
    /* The page is not declared again: the cell already on screen lays out
     * alone, and its neighbours keep their content. */
    EXPECT_EQ(1, glyph_root_layouts);
    EXPECT_EQ(1, glyph_cell_layouts[0]);
    EXPECT_EQ(2, glyph_cell_layouts[1]);
    EXPECT_EQ(1, glyph_cell_layouts[2]);
    Focal_reset(ui);
}

UTEST(toolkit, arriving_metrics_relayout_a_cell_whose_inline_text_was_estimated)
{
    struct Focal_LayerLayoutHooks hooks = {.measure = glyph_measure, .estimated = glyph_estimated};
    glyph_estimates = glyph_root_layouts = 0;
    glyphs_cold = 1;
    glyph_keep_cells = 1;
    memset(glyph_cell_layouts, 0, sizeof glyph_cell_layouts);
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_frame(ui, glyph_scrolled_page, 0, 1, 0);
    ASSERT_EQ(1, glyph_root_layouts);
    for (int i = 0; i < 3; ++i) ASSERT_EQ(1, glyph_cell_layouts[i]);
    glyphs_cold = glyph_estimates = 0;
    Focal_invalidateMeasurements(ui);
    Focal_frame(ui, glyph_scrolled_page, 0, 1, 16);
    EXPECT_FALSE(Focal_error(ui));
    /* The text sits in an inline layer inside the cell: the cell that holds
     * it lays out again, and the page stays as laid out. */
    EXPECT_EQ(1, glyph_root_layouts);
    EXPECT_EQ(1, glyph_cell_layouts[0]);
    EXPECT_EQ(2, glyph_cell_layouts[1]);
    EXPECT_EQ(1, glyph_cell_layouts[2]);
    Focal_reset(ui);
}

UTEST(toolkit, arriving_metrics_redeclare_an_estimated_inline_pass)
{
    struct Focal_LayerLayoutHooks hooks = {.measure = glyph_measure, .estimated = glyph_estimated};
    glyph_estimates = glyph_root_layouts = 0;
    glyphs_cold = 1;
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_frame(ui, glyph_inline, 0, 1, 0);
    ASSERT_EQ(1, glyph_root_layouts);
    glyphs_cold = glyph_estimates = 0;
    Focal_invalidateMeasurements(ui);
    Focal_frame(ui, glyph_inline, 0, 1, 16);
    EXPECT_FALSE(Focal_error(ui));
    EXPECT_EQ(2, glyph_root_layouts);
    Focal_reset(ui);
}

/* A flight that starts at the frame showing it. */
static void presentation_wait(void)
{
    struct Focal_Flight flight;
    memset(&flight, 0, sizeof flight);
    flight.curve = Focal_Curve_timed(100.0f, FOCAL_EASE_LINEAR);
    flight.target = 1.0f;
    flight.flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_AT_PRESENTATION;
    (void)Focal_animate(root_layer, 0, &flight);
}
static void presentation_wait_scoped(void *context)
{
    (void)context;
    presentation_wait();
}
static void presentation_wait_test(void) { Focal_step(ui, presentation_wait_scoped, 0); }
static void sequence_screen(const void *props)
{
    /* Two flights of one pass share its presentation. */
    if (props) {
        presentation_wait();
        presentation_wait();
    }
    CLAY(CLAY_ID("sequence"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
}

UTEST(toolkit, captured_sequence_survives_layout_and_rejects_stale_scanout)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    const struct Focal_FramePass *pass;
    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_frame(ui, sequence_screen, ui, 1, 100);
    ASSERT_TRUE(Focal_frameSequence(ui) == 1);
    ASSERT_TRUE(Focal_Presentation_waiting(ui));
    pass = Focal_captureFrame(ui);
    ASSERT_TRUE(pass->sequence == 1 && pass->waiting);
    /* Layout may advance while the renderer uploads the captured batch. */
    Focal_frame(ui, sequence_screen, 0, 2, 116);
    ASSERT_TRUE(Focal_frameSequence(ui) == 2 && pass->sequence == 1);
    Focal_frameDrawn(ui, 2); /* a different tree was not drawn */
    Focal_framePresented(ui, 120);
    ASSERT_TRUE(!pass->presented);
    Focal_frameDrawn(ui, pass->sequence);
    Focal_framePresented(ui, 124);
    /* Scanout queues acknowledgment; only the UI task consumes it. */
    ASSERT_TRUE(Focal_Presentation_waiting(ui));
    Focal_frame(ui, sequence_screen, 0, 2, 132);
    ASSERT_TRUE(!Focal_Presentation_waiting(ui));
    /* Input after capture needs a newer tree, even if the old one flips. */
    pass = Focal_captureFrame(ui);
    presentation_wait_test();
    Focal_frameDrawn(ui, pass->sequence);
    Focal_framePresented(ui, 140);
    Focal_frame(ui, sequence_screen, 0, 2, 148);
    ASSERT_TRUE(Focal_Presentation_waiting(ui));
    pass = Focal_captureFrame(ui);
    Focal_frameDrawn(ui, pass->sequence);
    Focal_framePresented(ui, 150);
    /* A new capture also consumes acknowledgment, before replacing its pass. */
    pass = Focal_captureFrame(ui);
    ASSERT_TRUE(!Focal_Presentation_waiting(ui) && !pass->waiting);
    /* Reset cancels an old app's in-flight acknowledgment. */
    Focal_frameDrawn(ui, pass->sequence);
    Focal_reset(ui);
    /* A retired root cannot keep scheduling work on stock frame signals. */
    ASSERT_TRUE(!Focal_pending(ui));
    Focal_signal(ui, 1u);
    ASSERT_TRUE(!Focal_pending(ui));
    presentation_wait_test();
    Focal_framePresented(ui, 160);
    Focal_frame(ui, sequence_screen, 0, 3, 164);
    ASSERT_TRUE(Focal_Presentation_waiting(ui));
    presentation_wait_test();
    Focal_frame(ui, sequence_screen, 0, 3, 180);
    ASSERT_TRUE(Focal_frameSequence(ui) > 2);
    pass = Focal_captureFrame(ui);
    Focal_frameDrawn(ui, pass->sequence);
    Focal_framePresented(ui, 184);
    Focal_frame(ui, sequence_screen, 0, 3, 196);
    ASSERT_TRUE(!Focal_Presentation_waiting(ui));
    Focal_reset(ui);
    Focal_animationRelease(ui);
    free(clay_memory);
    clay_memory = 0;
}

/* A fling hours after boot moves frame for frame like one at boot: the physics
 * keeps 1 ms clock steps instead of a float's 4 ms steps at 10 hours. */
#define FLING_FRAMES 90u
static void fling_trace(double start_ms, float offsets[FLING_FRAMES],
                        float opacities[FLING_FRAMES])
{
    struct Focal_ScrollPhysics view;
    Focal_ScrollPhysics_reset(&view, 0.0f, 300.0f, 6000.0f);
    Focal_ScrollPhysics_drag(&view, 0.0f);
    Focal_ScrollPhysics_drag(&view, -50.0f);
    Focal_ScrollPhysics_release(&view, -2500.0f);
    for (unsigned int frame = 0; frame < FLING_FRAMES; ++frame) {
        const double now = start_ms + (frame + 1u) * (1000.0 / 60.0);
        (void)Focal_ScrollSample_advance(&view, now);
        offsets[frame] = view.offset;
        opacities[frame] = Focal_ScrollSample_indicator(&view, 300.0f, 20.0f, 2.0f,
                                                         now + 600.0).opacity;
    }
}

UTEST(scroll_physics, fling_after_hours_of_uptime_matches_one_at_boot)
{
    float boot[FLING_FRAMES], later[FLING_FRAMES];
    float boot_fade[FLING_FRAMES], later_fade[FLING_FRAMES];
    fling_trace(0.0, boot, boot_fade);
    fling_trace(10.0 * 3600.0 * 1000.0, later, later_fade);
    EXPECT_TRUE(boot[FLING_FRAMES - 1u] > 100.0f);
    for (unsigned int frame = 0; frame < FLING_FRAMES; ++frame) {
        EXPECT_NEAR(later[frame], boot[frame], 0.01f);
        EXPECT_NEAR(later_fade[frame], boot_fade[frame], 0.001f);
    }
}

/* Let go at `velocity` 1000 pixels down a list whose content is `content`
 * long, resized to `resized` once `frames` frames are shown. No frame moves
 * it more than a frame's worth from the one before. Stores where it
 * rests. */
static void fling_resized(int *utest_result, float *rest, float velocity,
                          float content, float resized, unsigned int frames)
{
    struct Focal_ScrollPhysics view;
    double ms = 1000.0;
    float previous, step = 0.0f;
    Focal_ScrollPhysics_reset(&view, 1000.0f, 300.0f, content);
    Focal_ScrollSample_forget(&view);
    Focal_ScrollPhysics_drag(&view, 0.0f);
    Focal_ScrollPhysics_release(&view, -velocity);
    previous = view.offset;
    for (unsigned int frame = 0; frame < 600u; ++frame) {
        if (frame == frames) Focal_ScrollPhysics_resize(&view, 300.0f, resized);
        ms += 1000.0 / 60.0;
        const int moving = Focal_ScrollSample_advance(&view, ms);
        const float moved = fabsf(view.offset - previous);
        EXPECT_LE(moved, fabsf(velocity) / 60.0f + 1.0f);
        /* Nor does the change of length hold it up. */
        if (frames && frame <= frames + 2u && frame >= frames) EXPECT_GT(moved, 0.5f * step);
        step = moved;
        previous = view.offset;
        if (!moving) break;
    }
    EXPECT_EQ(FOCAL_SCROLL_REST, view.phase);
    EXPECT_EQ(view.offset, view.target);
    *rest = view.offset;
}

/* A list that changes length under a fling comes to rest where a fling in
 * the new length does. */
UTEST(scroll_physics, fling_ends_within_the_length_the_list_has_now)
{
    float free, rest;
    /* Longer: past the old end, as far as the fling goes. */
    fling_resized(utest_result, &free, 2400.0f, 9000.0f, 9000.0f, 0);
    EXPECT_GT(free, 1900.0f);
    fling_resized(utest_result, &rest, 2400.0f, 1700.0f, 9000.0f, 6);
    EXPECT_NEAR(free, rest, 1.0f);
    /* Shorter: at the new end. */
    fling_resized(utest_result, &rest, 2400.0f, 9000.0f, 1500.0f, 4);
    EXPECT_NEAR(1200.0f, rest, 0.01f);
    /* A fling that ends inside both is left alone. */
    fling_resized(utest_result, &rest, 2400.0f, 9000.0f, 8000.0f, 6);
    EXPECT_NEAR(free, rest, 0.01f);
    /* Toward the start, the end does not matter. */
    fling_resized(utest_result, &free, -1500.0f, 9000.0f, 9000.0f, 0);
    fling_resized(utest_result, &rest, -1500.0f, 9000.0f, 1700.0f, 6);
    EXPECT_NEAR(free, rest, 0.01f);
}

UTEST(scroll_physics, a_scroll_retargets_from_the_presented_position)
{
    struct Focal_ScrollPhysics view;
    const double start = 10.0 * 3600.0 * 1000.0;
    Focal_ScrollPhysics_reset(&view, 0.0f, 100.0f, 600.0f);
    Focal_ScrollPhysics_scrollTo(&view, 100.0f, start);
    EXPECT_TRUE(Focal_ScrollSample_advance(&view, start + 50.0));
    EXPECT_NEAR(view.offset, 57.8125f, 0.01f);
    Focal_ScrollPhysics_scrollTo(&view, 250.0f, start + 50.0);
    EXPECT_NEAR(view.offset, 57.8125f, 0.01f);
    EXPECT_TRUE(Focal_ScrollSample_advance(&view, start + 100.0));
    EXPECT_TRUE(Focal_ScrollSample_advance(&view, start + 150.0));
    EXPECT_NEAR(view.offset, 225.9765625f, 0.01f);
    /* The glide follows the wall clock: a frame delayed past the 200 ms end
     * draws the final position instead of stretching the animation. */
    EXPECT_FALSE(Focal_ScrollSample_advance(&view, start + 1150.0));
    EXPECT_NEAR(view.offset, 250.0f, 0.01f);
    /* From rest a far target is a viewport away; under way, two. */
    Focal_ScrollPhysics_scrollTo(&view, 0.0f, start + 1200.0);
    EXPECT_NEAR(view.offset, 100.0f, 0.01f);
    Focal_ScrollPhysics_scrollTo(&view, 450.0f, start + 1200.0);
    EXPECT_NEAR(view.offset, 250.0f, 0.01f);
}

UTEST(scroll_physics, a_scroll_with_slow_frames_ends_at_the_nominal_end_plus_one_frame)
{
    struct Focal_ScrollPhysics view;
    const double start = 10.0 * 3600.0 * 1000.0;
    const double frame_ms = 160.0;
    Focal_ScrollPhysics_reset(&view, 0.0f, 100.0f, 600.0f);
    Focal_ScrollPhysics_scrollTo(&view, 100.0f, start);
    /* First frame after the step: 160 ms of a 200 ms glide. */
    EXPECT_TRUE(Focal_ScrollSample_advance(&view, start + frame_ms));
    EXPECT_NEAR(view.offset, 99.2f, 0.01f);
    /* Second frame: the nominal end has passed, so this frame is final. */
    EXPECT_FALSE(Focal_ScrollSample_advance(&view, start + 2.0 * frame_ms));
    EXPECT_NEAR(view.offset, 100.0f, 0.01f);
}

/* ---- A sheet's list under its title band ------------------------------- */

/* The X100VI measures at 480: the title band is 48 high and a row is 57
 * (rows_per_page 7.5), the sheet's list viewport 360 (the guide and its gap
 * taken out). A sheet's option list reveals whole rows, so the row under the
 * title band's edge is never cut. */

#define SHEET_TITLE 48.0f
#define SHEET_ROW 57.0f
#define SHEET_ROWS 40u
#define SHEET_VIEWPORT 360.0f
#define SHEET_OPENING 10u

/* The rows' length and the list's viewport follow the display's height. */
static float sheet_row_length = SHEET_ROW, sheet_viewport = SHEET_VIEWPORT;
static uint32_t sheet_revision;

static float sheet_row_height(const void *context, uint32_t index)
{
    (void)context;
    (void)index;
    return sheet_row_length;
}

static void sheet_page(const void *props)
{
    struct model *m = (struct model *)props;
    CLAY(CLAY_ID("sheet"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
        CLAY(CLAY_ID("sheet-title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(SHEET_TITLE)}}}) {}
        FOCAL_SCROLL_VIEW(CLAY_ID("sheet-scroll"), &scroll_style,
                           .sizing = {CLAY_SIZING_GROW(0),
                                      CLAY_SIZING_FIXED(sheet_viewport)}) {
            (void)Focal_LazyList(CLAY_ID("sheet-rows"), &(struct Focal_LazyListProps){
                .count = SHEET_ROWS, .row_length = sheet_row_height, .row = row,
                .row_key = row_key, .context = m, .row_reveal = 1, .revision = sheet_revision,
                .focus = {.index = SHEET_OPENING, .serial = 1}});
        }
    }
}

static int sheet_frame(void)
{
    const int pending = Focal_frame(ui, sheet_page, &model, model.revision, now);
    host_state = Focal_animationHostDraw(ui, &tree, now);
    return pending || (host_state & (FOCAL_HOST_DREW | FOCAL_HOST_MORE));
}

static int sheet_settle(void)
{
    int frames = 0;
    do {
        now += 16;
        ++frames;
    } while (sheet_frame() && frames < 600);
    return frames;
}

/* The sheet's viewport top sits on a row boundary and the focused row wholly
 * inside the viewport. */
static void expect_whole_rows(int *utest_result, const struct Focal_LazyList *list,
                              const struct Focal_ScrollView *view, uint32_t index)
{
    const float offset = view->physics.offset;
    const float top = (float)index * SHEET_ROW, bottom = top + SHEET_ROW;
    EXPECT_TRUE(offset >= 0.0f && offset / SHEET_ROW == (float)(int)(offset / SHEET_ROW));
    EXPECT_TRUE(top >= offset - 0.5f && bottom <= offset + view->viewport_length + 0.5f);
    (void)list;
}

UTEST(toolkit, sheet_reveal_whole_rows)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0};
    struct Focal_LazyList *list;
    struct Focal_ScrollView *view;
    uint16_t rows_layer, scroll_layer;

    ASSERT_TRUE(setup_toolkit(&hooks));
    now = 0;
    model.revision = 1;
    model.selected = -1;
    EXPECT_TRUE(sheet_frame());
    EXPECT_TRUE(!Focal_error(ui) && !Focal_layoutError(ui));
    sheet_settle();
    rows_layer = Focal_Layer_find(&tree, CLAY_ID("sheet-rows").id);
    scroll_layer = Focal_Layer_find(&tree, CLAY_ID("sheet-scroll").id);
    ASSERT_TRUE(rows_layer != FOCAL_LAYER_NONE && scroll_layer != FOCAL_LAYER_NONE);
    list = owners[rows_layer].state;
    view = owners[scroll_layer].state;
    ASSERT_TRUE(list && view);
    EXPECT_NEAR(view->viewport_length, SHEET_VIEWPORT, 0.01f);
    EXPECT_TRUE(list->focused == SHEET_OPENING);
    /* The opening row's least whole-row offset: 11 rows down, six rows in. */
    EXPECT_NEAR(view->physics.offset, 5.0f * SHEET_ROW, 0.01f);
    expect_whole_rows(utest_result, list, view, SHEET_OPENING);

    /* Each move keeps the grid: one row of scroll a time. */
    for (uint32_t step = 1; step <= 6; ++step) {
        EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0));
        sheet_settle();
        EXPECT_TRUE(list->focused == SHEET_OPENING + step);
        EXPECT_NEAR(view->physics.offset, (5.0f + (float)step) * SHEET_ROW, 0.01f);
        expect_whole_rows(utest_result, list, view, list->focused);
    }
    /* Moving up inside the viewport does not scroll; leaving it does. */
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0));
    sheet_settle();
    EXPECT_NEAR(view->physics.offset, 11.0f * SHEET_ROW, 0.01f);
    for (uint32_t step = 0; step < 6; ++step) {
        EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0));
        sheet_settle();
        expect_whole_rows(utest_result, list, view, list->focused);
    }
    /* Up to the first row: the sheet's top. */
    while (list->focused > 0) {
        EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0));
        sheet_settle();
    }
    EXPECT_TRUE(view->physics.offset == 0.0f);
}

/* Every row that has a cell stands on its own place, on screen or not. */
static void expect_rows_apart(int *utest_result, const struct Focal_LazyList *list)
{
    for (uint32_t r = list->first_cell; r < list->first_cell + list->cell_count; ++r) {
        const uint16_t cell = Focal_Layer_find(&tree, Focal_LazyList_cellID(list->id, r));
        ASSERT_TRUE(cell != FOCAL_LAYER_NONE);
        EXPECT_NEAR(tree.layers[cell].model.frame_y, (float)r * sheet_row_length, 0.01f);
        EXPECT_NEAR(tree.layers[cell].model.height, sheet_row_length, 0.01f);
    }
}

/* An eye at the viewfinder lays the sheet out again, taller, and back on the
 * LCD. No row is drawn over another in any frame, the first row stays whole
 * and the focused one on screen. The revision has no part in it: 0 checks
 * every key again, 7 keeps the cells. */
UTEST(toolkit, sheet_rows_follow_the_display)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0};
    for (sheet_revision = 0; sheet_revision <= 7; sheet_revision += 7) {
        ASSERT_TRUE(setup_toolkit(&hooks));
        now = 0;
        model.revision = 1;
        model.selected = -1;
        (void)sheet_frame();
        sheet_settle();
        const struct Focal_LazyList *list = owners[Focal_Layer_find(&tree, CLAY_ID("sheet-rows").id)].state;
        const struct Focal_ScrollView *view = owners[Focal_Layer_find(&tree, CLAY_ID("sheet-scroll").id)].state;
        for (unsigned int part = 0; part < 3; ++part) {
            /* The opening row, the first and the last. */
            if (part) list_focus_test((struct Focal_LazyList *)list, part == 1 ? 0 : SHEET_ROWS - 1u, now);
            sheet_settle();
            for (unsigned int turn = 0; turn < 4; ++turn) {
                sheet_row_length = turn & 1 ? SHEET_ROW : 64.0f;
                sheet_viewport = turn & 1 ? SHEET_VIEWPORT : 420.0f;
                ++model.revision;
                for (unsigned int frame = 0; frame < 60; ++frame) {
                    now += 16;
                    (void)sheet_frame();
                    expect_rows_apart(utest_result, list);
                    const float top = (float)list->focused * sheet_row_length - view->physics.offset;
                    EXPECT_TRUE(top >= -0.5f && top + sheet_row_length <= view->viewport_length + 0.5f);
                    if (part < 2) {
                        const float rows = view->physics.offset / sheet_row_length;
                        EXPECT_NEAR(rows, (float)(int)(rows + 0.5f), 0.001f);
                    }
                }
                EXPECT_TRUE(!Focal_error(ui) && !Focal_layoutError(ui));
            }
        }
    }
    sheet_revision = 0;
}

/* ---- A display with no frame clock ------------------------------------- */

/* Frames at one time, as a display draws them that has no frame clock,
 * until nothing is pending. */
static int still_settle(void)
{
    int frames = 0;
    while (sheet_frame() && frames < 100) ++frames;
    return frames;
}

static int still_move(uint8_t direction, uint32_t time_ms)
{
    struct Focal_Event event = {0};
    event.kind = FOCAL_MOVE;
    event.direction = direction;
    event.time_ms = time_ms;
    return Focal_dispatch(ui, &event);
}

struct still_request {
    struct Focal_ScrollView *view;
    int request;
    uint32_t time_ms;
};

static void still_request_call(void *context)
{
    const struct still_request *call = context;
    if (call->request == 0)
        Focal_ScrollView_scrollTo(call->view, 3.0f * SHEET_ROW, 0, call->time_ms);
    else if (call->request == 1)
        Focal_ScrollView_reveal(call->view, 20.0f * SHEET_ROW, 21.0f * SHEET_ROW, 0.0f,
                                call->time_ms);
    else
        Focal_ScrollView_center(call->view, 10.0f * SHEET_ROW, 11.0f * SHEET_ROW,
                                call->time_ms);
}

/* Every frame is laid out at time 0 and a key carries the kernel's time, as
 * on a display that draws only what changed. A scroll a key starts would
 * never move there. With still frames it is where it would come to rest
 * when the key returns, and nothing stays in motion. */
UTEST(toolkit, still_frames_scroll_at_once)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0};
    struct Focal_LazyList *list;
    struct Focal_ScrollView *view;
    uint16_t rows_layer, scroll_layer;
    uint32_t time_ms = 5000;

    /* Without them the opening reveal and a move stay in motion: no frame
     * at time 0 advances them. */
    ASSERT_TRUE(setup_toolkit(&hooks));
    now = 0;
    model.revision = 1;
    model.selected = -1;
    EXPECT_TRUE(sheet_frame());
    (void)still_settle();
    scroll_layer = Focal_Layer_find(&tree, CLAY_ID("sheet-scroll").id);
    ASSERT_TRUE(scroll_layer != FOCAL_LAYER_NONE);
    view = owners[scroll_layer].state;
    ASSERT_TRUE(view != 0);
    EXPECT_TRUE(view->physics.offset == 0.0f);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_FOCUS);
    /* The reveal is a flight the table holds: it waits for a later time. */
    EXPECT_TRUE(host_state & (FOCAL_HOST_MORE | FOCAL_HOST_WAITING));

    ASSERT_TRUE(setup_toolkit(&hooks));
    Focal_setStillFrames(ui, 1);
    model.revision = 1;
    EXPECT_TRUE(sheet_frame());
    (void)still_settle();
    EXPECT_TRUE(!Focal_error(ui) && !Focal_layoutError(ui));
    rows_layer = Focal_Layer_find(&tree, CLAY_ID("sheet-rows").id);
    scroll_layer = Focal_Layer_find(&tree, CLAY_ID("sheet-scroll").id);
    ASSERT_TRUE(rows_layer != FOCAL_LAYER_NONE && scroll_layer != FOCAL_LAYER_NONE);
    list = owners[rows_layer].state;
    view = owners[scroll_layer].state;
    ASSERT_TRUE(list && view);
    /* The list opens on its eleventh row, where the moving reveal ends. */
    EXPECT_TRUE(list->focused == SHEET_OPENING);
    EXPECT_NEAR(view->physics.offset, 5.0f * SHEET_ROW, 0.01f);
    EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_REST);
    EXPECT_TRUE(!Focal_pending(ui));
    expect_whole_rows(utest_result, list, view, SHEET_OPENING);

    /* Each move down is one row of scroll when the key returns, and the
     * frames after it leave nothing pending. */
    for (uint32_t step = 1; step <= 6; ++step) {
        EXPECT_TRUE(still_move(FOCAL_DOWN, time_ms += 400));
        EXPECT_NEAR(view->physics.offset, (5.0f + (float)step) * SHEET_ROW, 0.01f);
        EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_REST);
        (void)still_settle();
        EXPECT_TRUE(!Focal_pending(ui));
        EXPECT_TRUE(list->focused == SHEET_OPENING + step);
        EXPECT_NEAR(view->physics.offset, (5.0f + (float)step) * SHEET_ROW, 0.01f);
        expect_whole_rows(utest_result, list, view, list->focused);
        EXPECT_TRUE(Focal_Layer_find(&tree, Focal_LazyList_cellID(list->id, list->focused)) !=
                    FOCAL_LAYER_NONE);
    }
    /* Back up to the first row: the list's top. */
    while (list->focused > 0) {
        EXPECT_TRUE(still_move(FOCAL_UP, time_ms += 400));
        (void)still_settle();
        expect_whole_rows(utest_result, list, view, list->focused);
    }
    EXPECT_TRUE(view->physics.offset == 0.0f);
    /* A scroll that is asked for, a reveal and a centering land too. */
    for (int request = 0; request < 3; ++request) {
        static const float rests[3] = {3.0f * SHEET_ROW, 21.0f * SHEET_ROW - SHEET_VIEWPORT,
                                       10.5f * SHEET_ROW - SHEET_VIEWPORT / 2.0f};
        struct still_request call = {view, request, time_ms += 400};
        Focal_step(ui, still_request_call, &call);
        EXPECT_NEAR(view->physics.offset, rests[request], 0.01f);
        EXPECT_TRUE(view->physics.phase == FOCAL_SCROLL_REST);
    }
    (void)still_settle();
    EXPECT_TRUE(!Focal_pending(ui));
    EXPECT_TRUE(!Focal_error(ui) && !Focal_layoutError(ui));
    Focal_setStillFrames(ui, 0);
}

static void transform_layer(void *context)
{
    uint16_t layer = *(const uint16_t *)context;
    Focal_setLayerPosition(layer, 13, -7);
    Focal_setLayerScale(layer, .75f, 1.5f);
}

UTEST(toolkit, placement_preserves_layer_content)
{
    const struct Focal_LayerLayoutHooks hooks = {0};
    ASSERT_TRUE(setup_toolkit(&hooks));
    const uint32_t revision = layers[root_layer].model.content_revision;
    Focal_LayerTree_drawn(&tree, WIDTH, HEIGHT);
    Focal_step(ui, transform_layer, &root_layer);
    EXPECT_EQ(revision, layers[root_layer].model.content_revision);
    EXPECT_EQ(13.0f, layers[root_layer].model.position_x);
    EXPECT_EQ(-7.0f, layers[root_layer].model.position_y);
    EXPECT_EQ(.75f, layers[root_layer].model.scale_x);
    EXPECT_EQ(1.5f, layers[root_layer].model.scale_y);
    EXPECT_TRUE(!Focal_error(ui));

    Focal_LayerTree_drawn(&tree, WIDTH, HEIGHT);
    Focal_step(ui, transform_layer, &root_layer);
    struct FM_Rect damage[2];
    EXPECT_EQ(0u, Focal_LayerTree_damage(&tree, WIDTH, HEIGHT, damage, 0, 2));
    Focal_reset(ui);
}

static uint32_t passes[4];
static unsigned int pass_reads;

static void pass_page(const void *props)
{
    (void)props;
    if (pass_reads < 4) passes[pass_reads++] = Focal_framePass();
    if (pass_reads < 4) passes[pass_reads++] = Focal_framePass();
}

static void pass_step(void *context) { *(uint32_t *)context = Focal_framePass(); }

/* One number for all of a frame's layout, another for the next one's, and
 * none outside: what a component keeps under it lasts for that frame. */
UTEST(toolkit, frame_pass_names_one_layout)
{
    const struct Focal_LayerLayoutHooks hooks = {0};
    uint32_t outside = 1;
    ASSERT_TRUE(setup_toolkit(&hooks));
    pass_reads = 0;
    (void)Focal_frame(ui, pass_page, 0, 1, 0);
    ASSERT_EQ(2u, pass_reads);
    (void)Focal_frame(ui, pass_page, 0, 2, 16);
    ASSERT_EQ(4u, pass_reads);
    EXPECT_TRUE(passes[0] != 0 && passes[2] != 0);
    EXPECT_EQ(passes[0], passes[1]);
    EXPECT_EQ(passes[2], passes[3]);
    EXPECT_NE(passes[0], passes[2]);
    Focal_step(ui, pass_step, &outside);
    EXPECT_EQ(0u, outside);
    EXPECT_EQ(0u, Focal_framePass());
    Focal_reset(ui);
}

/* A flying scroll offset is drawn on whole pixels while the flight keeps
 * the float: the content's bounds origin is whole on every frame. */
UTEST(toolkit, flying_scroll_offset_is_drawn_on_whole_pixels)
{
    struct Focal_LayerLayoutHooks hooks = {Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    const struct Focal_ScrollView *view;
    int moving = 0, frames = 0;

    ASSERT_TRUE(setup_toolkit(&hooks));
    EXPECT_TRUE(frame());
    settle();
    view = scroll_state();
    ASSERT_TRUE(view != 0);
    for (int i = 0; i < 15; ++i) {
        now += 50;
        EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0));
        frame();
    }
    do {
        const uint16_t content = Focal_Layer_find(&tree, view->content_id);
        ASSERT_TRUE(content != FOCAL_LAYER_NONE);
        if (Focal_ScrollPhysics_moving(&view->physics)) {
            const float origin = tree.layers[content].model.bounds_origin_y;
            ++moving;
            EXPECT_TRUE(origin == (float)(int)origin);
        }
        now += 16;
        ++frames;
    } while (frame() && frames < 600);
    EXPECT_TRUE(moving > 4);
}

UTEST(toolkit, step_from_out_of_range_focus)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    struct model saved = model;
    struct Focal_LazyList *list;
    ASSERT_TRUE(setup_toolkit(&hooks));
    model = (struct model){.show_list = 1, .values_revision = 1, .revision = 1, .selected = -1};
    now = 1000;
    frame();
    settle();
    list = (struct Focal_LazyList *)list_state();
    ASSERT_TRUE(list != 0);

    /* Default (no_step_from_none = 0) matches main: wrapping list. */
    list_focus_test(list, FOCAL_LAZY_NO_FOCUS, now);
    ASSERT_EQ(FOCAL_LAZY_NO_FOCUS, list->focused);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0) && list->focused == 0u);
    list_focus_test(list, FOCAL_LAZY_NO_FOCUS, now);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == ROWS - 1u);
    list_focus_test(list, FOCAL_LAZY_NO_FOCUS, now);
    EXPECT_TRUE(dispatch(FOCAL_ADJUST, 0, 1) && list->focused == 0u);
    list_focus_test(list, FOCAL_LAZY_NO_FOCUS, now);
    EXPECT_TRUE(dispatch(FOCAL_ADJUST, 0, -1) && list->focused == ROWS - 1u);
    list->focused = ROWS;
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == ROWS - 1u);
    list->focused = ROWS;
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0) && list->focused == 0u);

    /* Default (no_step_from_none = 0) matches main: non-wrapping list. */
    model.no_wrap = 1;
    ++model.revision;
    frame();
    list_focus_test(list, FOCAL_LAZY_NO_FOCUS, now);
    EXPECT_TRUE(!dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == FOCAL_LAZY_NO_FOCUS);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_DOWN, 0) && list->focused == 0u);
    list->focused = ROWS;
    EXPECT_TRUE(!dispatch(FOCAL_MOVE, FOCAL_DOWN, 0) && list->focused == ROWS);
    EXPECT_TRUE(dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == ROWS - 1u);

    /* Opt-in (no_step_from_none = 1, set by X-T3 MenuRows): steps from
     * out-of-range focus stay unanchored instead of jumping to an end row. */
    model.no_wrap = 0;
    model.no_step_from_none = 1;
    ++model.revision;
    frame();
    list_focus_test(list, FOCAL_LAZY_NO_FOCUS, now);
    ASSERT_EQ(FOCAL_LAZY_NO_FOCUS, list->focused);
    EXPECT_TRUE(!dispatch(FOCAL_MOVE, FOCAL_DOWN, 0) && list->focused == FOCAL_LAZY_NO_FOCUS);
    EXPECT_TRUE(!dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == FOCAL_LAZY_NO_FOCUS);
    EXPECT_TRUE(!dispatch(FOCAL_ADJUST, 0, 1) && list->focused == FOCAL_LAZY_NO_FOCUS);
    EXPECT_TRUE(!dispatch(FOCAL_ADJUST, 0, -1) && list->focused == FOCAL_LAZY_NO_FOCUS);
    list->focused = ROWS;
    EXPECT_TRUE(!dispatch(FOCAL_MOVE, FOCAL_UP, 0) && list->focused == ROWS);
    EXPECT_TRUE(!dispatch(FOCAL_MOVE, FOCAL_DOWN, 0) && list->focused == ROWS);

    model = saved;
    Focal_reset(ui);
}

struct prefetch_probe {
    struct model *model;
    uint8_t no_prefetch;
    struct Focal_FocusRequest focus;
};

static void prefetch_page(const void *props)
{
    const struct prefetch_probe *probe = props;
    FOCAL_SCROLL_VIEW(CLAY_ID("prefetch-scroll"), &scroll_style,
                       .sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(SHEET_VIEWPORT)}) {
        (void)Focal_LazyList(CLAY_ID("prefetch-rows"), &(struct Focal_LazyListProps){
            .count = SHEET_ROWS, .row_length = sheet_row_height, .row = row,
            .row_key = row_key, .revision = 1, .context = probe->model,
            .no_prefetch = probe->no_prefetch, .focus = probe->focus});
    }
}

static void prefetch_settle(struct prefetch_probe *probe)
{
    for (int i = 0; i < 40; ++i) {
        now += 16;
        (void)Focal_frame(ui, prefetch_page, probe, model.revision, now);
        (void)Focal_animationHostDraw(ui, &tree, now);
    }
}

UTEST(toolkit, lazy_list_no_prefetch_and_requested_focus)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    struct prefetch_probe probe = {&model, 1, {.index = 0, .serial = 1}};
    uint16_t rows_layer, scroll_layer;
    struct Focal_LazyList *list;
    struct Focal_ScrollView *view;
    uint32_t visible_count;

    ASSERT_TRUE(setup_toolkit(&hooks));
    now = 0;
    model.revision = 1;
    EXPECT_TRUE(Focal_frame(ui, prefetch_page, &probe, model.revision, now));
    now += 16;
    /* With no_prefetch set, only visible cells are built and no extra prefetch
     * frame stays pending. */
    EXPECT_FALSE(Focal_frame(ui, prefetch_page, &probe, model.revision, now));
    rows_layer = Focal_Layer_find(&tree, CLAY_ID("prefetch-rows").id);
    scroll_layer = Focal_Layer_find(&tree, CLAY_ID("prefetch-scroll").id);
    ASSERT_TRUE(rows_layer != FOCAL_LAYER_NONE && scroll_layer != FOCAL_LAYER_NONE);
    list = owners[rows_layer].state;
    view = owners[scroll_layer].state;
    ASSERT_TRUE(list && view);
    visible_count = list->rows.visible_end - list->rows.visible_first;
    EXPECT_EQ(visible_count, list->cell_count);

    /* A focus request scrolls to a far row, from a viewport away. */
    probe.focus = (struct Focal_FocusRequest){
        .index = 25, .serial = 2, .reveal_first = 25, .reveal_end = 26};
    ++model.revision;
    now += 16;
    EXPECT_TRUE(Focal_frame(ui, prefetch_page, &probe, model.revision, now));
    EXPECT_EQ(25u, list->focused);
    EXPECT_EQ(FOCAL_SCROLL_FOCUS, view->physics.phase);
    EXPECT_NEAR(view->physics.target - view->physics.viewport, view->physics.offset, 0.5f);
    prefetch_settle(&probe);
    EXPECT_GT(view->physics.offset, 500.0f);

    /* A fling still running ends where the request asks. */
    for (int step = 0; step <= 6; ++step) {
        touch(step == 0 ? FOCAL_TOUCH_BEGAN : step == 6 ? FOCAL_TOUCH_ENDED : FOCAL_TOUCH_MOVED,
              300, 160.0f - 25.0f * (float)(step < 6 ? step : 5));
        dispatch_touches();
        (void)Focal_frame(ui, prefetch_page, &probe, model.revision, now);
        now += 16;
    }
    ASSERT_EQ(FOCAL_SCROLL_FLING, view->physics.phase);
    probe.focus.index = 3;
    probe.focus.serial = 3;
    probe.focus.reveal_first = 3;
    probe.focus.reveal_end = 4;
    ++model.revision;
    now += 16;
    EXPECT_TRUE(Focal_frame(ui, prefetch_page, &probe, model.revision, now));
    EXPECT_EQ(3u, list->focused);
    EXPECT_EQ(FOCAL_SCROLL_FOCUS, view->physics.phase);
    prefetch_settle(&probe);
    EXPECT_NEAR(3 * list->row_length, view->physics.offset, 0.5f);

    /* Clearing no_prefetch resumes ahead-row prefetching. */
    probe.no_prefetch = 0;
    ++model.revision;
    for (int i = 0; i < 20; ++i) {
        now += 16;
        (void)Focal_frame(ui, prefetch_page, &probe, model.revision, now);
    }
    EXPECT_GT(list->cell_count, list->rows.visible_end - list->rows.visible_first);
    EXPECT_TRUE(!Focal_error(ui) && !Focal_layoutError(ui));
}

UTEST_MAIN()

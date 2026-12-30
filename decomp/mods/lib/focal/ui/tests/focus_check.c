/* Focus group checks for a grid whose members flow in rows: keys, the dial
 * in declaration order, and taps that focus first, driven through frames,
 * keys and touch frames. Glyphs are layer-layout's test stand-ins. */
#include "focal_focus.h"
#include "x70_glyphs.h"
#include "utest.h"
#include <stdlib.h>
#include <string.h>

#define WIDTH 720.0f
#define HEIGHT 480.0f
#define LAYERS 64
#define ITEMS 4096
#define TEXT_BYTES 4096
#define ELEMENTS 256
#define CLOCK_PER_MS 3000.0
#define COLUMNS 4u
#define TILES 12u
#define TILE 100.0f
#define GAP 20.0f
/* The tile that cannot take focus. */
#define DISABLED 6u
#define NONE 0xffffffffu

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
static void *clay_memory;
static struct x70_glyphs glyph_cache;
static double now = 1000.0;

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

struct app {
    uint32_t revision;
    uint32_t group;
    uint32_t focused, selected; /* tile indexes, or NONE */
    unsigned int focus_reports;
    uint8_t wraps;
    uint8_t sheet;                  /* a group above the grid holds focus */
    uint32_t current;               /* the grid's Focal_FocusGroup_current */
};
static struct app app;

static uint32_t member(unsigned int index) { return Focal_childID(app.group, index + 1u); }

static uint32_t index_of(uint32_t element)
{
    for (unsigned int i = 0; i < TILES; ++i)
        if (member(i) == element) return i;
    return NONE;
}

static void on_focus(void *context, uint32_t element)
{
    struct app *state = context;
    state->focused = index_of(element);
    ++state->focus_reports;
}

static void on_select(void *context, uint32_t element)
{
    ((struct app *)context)->selected = index_of(element);
}

static int hold_edge(void *context, uint8_t direction)
{
    (void)context;
    (void)direction;
    return 1;
}

static void screen(const void *props)
{
    (void)props;
    app.group = CLAY_ID("grid").id;
    const struct Focal_FocusGroupProps group = {
        .preferred = member(1), .takes_focus = 1, .flows = 1, .wraps = app.wraps,
        .dial = FOCAL_FOCUS_DIAL_ORDER, .tap_focuses_first = 1,
        .on_focus = on_focus, .on_select = on_select, .leave = hold_edge, .context = &app,
    };
    const struct Focal_FocusGroup *grid = Focal_FocusGroup_open(CLAY_ID("grid"), &group,
        (Clay_LayoutConfig){.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                            .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = GAP});
    app.current = grid ? Focal_FocusGroup_current(grid) : 0;
    {
        for (unsigned int row = 0; row * COLUMNS < TILES; ++row) {
            CLAY(CLAY_IDI("row", row), {.layout = {.childGap = GAP}}) {
                for (unsigned int column = 0; column < COLUMNS; ++column) {
                    const unsigned int index = row * COLUMNS + column;
                    /* A member holding an interactive tile, as a grid's
                     * cell holds the tile its source draws. */
                    CLAY(((Clay_ElementId){.id = member(index)}), {
                        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
                        .focusable = index != DISABLED,
                    }) {
                        CLAY(CLAY_IDI("tile", index), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(TILE),
                                                  CLAY_SIZING_FIXED(TILE)}},
                            .interactive = true,
                        }) {}
                    }
                }
            }
        }
    }
    Focal_FocusGroup_close();
    if (app.sheet) {
        static const struct Focal_FocusGroupProps sheet = {0};
        FOCAL_FOCUS_GROUP(CLAY_ID("sheet"), &sheet,
                          .sizing = {CLAY_SIZING_FIXED(TILE), CLAY_SIZING_FIXED(TILE)}) {
            CLAY(CLAY_ID("sheet-item"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                .focusable = true}) {}
        }
    }
}

static void enter(void *context)
{
    (void)Focal_focusEnter(*(const uint32_t *)context);
}

static int setup(uint8_t wraps)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    uint16_t root;
    if (ui) Focal_reset(ui);
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, WIDTH, HEIGHT);
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    ui = Focal_create(ui_storage, Focal_storageSize());
    if (!ui || Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks) != 0)
        return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    memset(&app, 0, sizeof app);
    app.revision = 1;
    app.focused = app.selected = NONE;
    app.wraps = wraps;
    return !Focal_error(ui);
}

static void settle(void)
{
    int frames = 0, drawn;
    do {
        now += 16;
        drawn = Focal_frame(ui, screen, &app, app.revision, now);
        if (Focal_Presentation_waiting(ui)) {
            const struct Focal_FramePass *pass = Focal_captureFrame(ui);
            Focal_frameDrawn(ui, pass->sequence);
            Focal_framePresented(ui, (uint32_t)now);
            (void)Focal_captureFrame(ui);
        }
    } while ((drawn || Focal_pending(ui) || Focal_presentationAwaited(ui)) && ++frames < 600);
}

static void send(uint8_t kind, uint8_t direction, int16_t amount)
{
    struct Focal_Event event;
    memset(&event, 0, sizeof event);
    event.kind = kind;
    event.direction = direction;
    event.amount = amount;
    event.time_ms = now;
    (void)Focal_dispatch(ui, &event);
    settle();
}

static void move(uint8_t direction) { send(FOCAL_MOVE, direction, 0); }
static void dial(int16_t detents) { send(FOCAL_ADJUST, 0, detents); }

static struct Focal_TouchReport report;
static unsigned int reports;

static int touch_read(void *context, struct Focal_TouchReport *out)
{
    (void)context;
    if (!reports) return 0;
    *out = report;
    reports = 0;
    return 1;
}

static struct Focal_TouchInput touch_input = {touch_read, 0};

static const struct Focal_GestureParams gesture_params = {
    .clock_per_ms = 3000.0f, .pan_threshold = 10.0f, .tap_movement = 10.0f,
    .tap_max_ms = 500.0f, .long_press_ms = 500.0f, .long_press_slop = 10.0f,
    .content_touch_delay_ms = 150.0f, .velocity_previous_weight = 0.8f,
    .velocity_limit = 10000.0f, .release_still_ms = 50.0f, .prediction_ms = 0.0f,
    .edge_width = 35.0f, .edge_threshold = 10.0f, .edge_corridor = 40.0f,
    .edge_corridor_floor = 20.0f, .edge_corridor_ms = 300.0f,
    .swipe_fraction = 0.25f, .swipe_velocity = 500.0f,
};

static void touch(uint8_t phase, float x, float y)
{
    struct Focal_TouchFrame input;
    struct Focal_Event event;
    memset(&report, 0, sizeof report);
    report.time = (uint32_t)(now * CLOCK_PER_MS);
    report.time_ms = now;
    report.x = x;
    report.y = y;
    report.phase = phase;
    report.timed = 1;
    reports = 1;
    memset(&input, 0, sizeof input);
    input.input = &touch_input;
    input.params = &gesture_params;
    input.now = (uint32_t)(now * CLOCK_PER_MS);
    input.now_ms = now;
    memset(&event, 0, sizeof event);
    event.kind = FOCAL_TOUCHES;
    event.time_ms = now;
    event.touches = &input;
    (void)Focal_dispatch(ui, &event);
}

/* A tap on the middle of tile `index`. */
static void tap_tile(unsigned int index)
{
    const float x = (float)(index % COLUMNS) * (TILE + GAP) + TILE / 2.0f;
    const float y = (float)(index / COLUMNS) * (TILE + GAP) + TILE / 2.0f;
    touch(FOCAL_TOUCH_BEGAN, x, y);
    now += 40;
    touch(FOCAL_TOUCH_ENDED, x, y);
    settle();
}

UTEST(focus_group, flowing_rows_continue_in_reading_order)
{
    ASSERT_TRUE(setup(1));
    settle();
    EXPECT_EQ(1u, app.focused);
    move(FOCAL_RIGHT);
    move(FOCAL_RIGHT);
    EXPECT_EQ(3u, app.focused);
    /* Past a row's end to the next row's first, and back. */
    move(FOCAL_RIGHT);
    EXPECT_EQ(4u, app.focused);
    move(FOCAL_LEFT);
    EXPECT_EQ(3u, app.focused);
    move(FOCAL_RIGHT);
    /* A tile that cannot take focus is passed over. */
    move(FOCAL_RIGHT);
    move(FOCAL_RIGHT);
    EXPECT_EQ(7u, app.focused);
    /* UP and DOWN keep the column, wrapping at its ends. */
    move(FOCAL_DOWN);
    EXPECT_EQ(11u, app.focused);
    move(FOCAL_DOWN);
    EXPECT_EQ(3u, app.focused);
    move(FOCAL_UP);
    EXPECT_EQ(11u, app.focused);
    /* The last member wraps to the first and back. */
    move(FOCAL_RIGHT);
    EXPECT_EQ(0u, app.focused);
    move(FOCAL_LEFT);
    EXPECT_EQ(11u, app.focused);
    EXPECT_EQ(NONE, app.selected);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(focus_group, flowing_rows_stop_at_the_ends_without_wrapping)
{
    ASSERT_TRUE(setup(0));
    settle();
    move(FOCAL_LEFT);
    EXPECT_EQ(0u, app.focused);
    move(FOCAL_LEFT);
    EXPECT_EQ(0u, app.focused);
    dial(-1);
    EXPECT_EQ(0u, app.focused);
    dial(20);
    EXPECT_EQ(11u, app.focused);
    move(FOCAL_RIGHT);
    EXPECT_EQ(11u, app.focused);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(focus_group, order_dial_steps_through_members)
{
    ASSERT_TRUE(setup(1));
    settle();
    dial(1);
    EXPECT_EQ(2u, app.focused);
    dial(3);
    EXPECT_EQ(5u, app.focused);
    /* One detent passes over the tile that cannot take focus. */
    dial(1);
    EXPECT_EQ(7u, app.focused);
    dial(-2);
    EXPECT_EQ(4u, app.focused);
    dial(-5);
    EXPECT_EQ(11u, app.focused);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(focus_group, tap_inside_a_member_focuses_then_selects)
{
    ASSERT_TRUE(setup(1));
    settle();
    tap_tile(9);
    EXPECT_EQ(9u, app.focused);
    EXPECT_EQ(NONE, app.selected);
    tap_tile(9);
    EXPECT_EQ(9u, app.selected);
    /* The tile that cannot take focus takes neither. */
    app.selected = NONE;
    tap_tile(DISABLED);
    EXPECT_EQ(9u, app.focused);
    EXPECT_EQ(NONE, app.selected);
    send(FOCAL_ACTIVATE, 0, 0);
    EXPECT_EQ(9u, app.selected);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(focus_group, current_member_stays_while_focus_is_above_the_group)
{
    ASSERT_TRUE(setup(1));
    settle();
    move(FOCAL_RIGHT);
    ++app.revision;
    settle();
    EXPECT_EQ(member(2), app.current);
    /* A sheet the tile opened takes focus; the grid still names its tile. */
    app.sheet = 1;
    ++app.revision;
    settle();
    const uint32_t sheet = CLAY_ID("sheet").id;
    Focal_step(ui, enter, (void *)&sheet);
    ++app.revision;
    settle();
    EXPECT_TRUE(Focal_focusElement(ui) == CLAY_ID("sheet-item").id);
    EXPECT_EQ(NONE, app.focused);
    EXPECT_EQ(member(2), app.current);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST_MAIN()

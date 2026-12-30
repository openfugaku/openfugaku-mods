/* Adjustment list checks: keys, the dial, horizontal drags and swipes on a
 * scale, taps on a strip and vertical scrolling, driven through frames and
 * touch frames. Glyphs are layer-layout's test stand-ins. */
#include "AdjustmentList.h"
#include "../../ui/tests/animation_host.h"
#include "SectionFrame.h"
#include "ShiftMap.h"
#include "FlyOutPicker.h"
#include "focal_components.h"
#include "fm_focal_host_renderer.h"
#include "focal_layout_text.h"
#include "focal_scroll_view.h"
#include "focal_ui.h"
#include "utest.h"
#include "x70_glyphs.h"
#include "x70_vectors.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define WIDTH 720.0f
#define HEIGHT 480.0f
#define LAYERS 192
#define ITEMS 16384
#define TEXT_BYTES 16384
#define ELEMENTS 384
#define CLOCK_PER_MS 3000.0
#define TOUCH_CAPACITY 64u
#define ROWS 12u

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
/* The stand-in measure reads only the cache's tracking. */
static struct x70_glyphs glyph_marker;
static double now = 1000.0;

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

int FM_FocalRenderer_glyphBounds(unsigned int code, unsigned int size, int *left, unsigned int *width)
{
    (void)code;
    *left = 0;
    *width = size;
    return 1;
}

unsigned int x70_vectors_shadow_id(unsigned int source, float radius)
{
    (void)source;
    (void)radius;
    return 0;
}

unsigned int x70_vectors_shadow_padding(unsigned int id)
{
    (void)id;
    return 0;
}

/* ---- The app ----------------------------------------------------------- */

struct app {
    uint32_t focused, revision, geometry_revision;
    uint16_t current[ROWS];
    unsigned int choice_reads[ROWS];
    int inert;
    int revision_labels;
    int sets;
    int refuses;                /* the app keeps its value, as at a camera limit */
};
static struct app app;

static const char *const effects[] = {"OFF", "WEAK", "STRONG"};
static const char *const levels[] = {"-4", "-3", "-2", "-1", "0", "+1", "+2", "+3", "+4"};

/* Even rows are strips, odd rows scales; row 6 is a switch, rows 2 and 3
 * share an icon. Row 4 is as long as FILM SIMULATION with every SD card film. */
#define LONG_ROW 4u
#define LONG_CHOICES 38u
static void row(const void *context, uint32_t index, struct Focal_AdjustmentRow *out)
{
    (void)context;
    const int scale = index % 2;
    const int toggle = index == 6;
    *out = (struct Focal_AdjustmentRow){
        .icon = {FOCAL_ARTWORK_VECTOR, 0xff000600u + index, 80, 48},
        .continues = index == 3,
        .kind = toggle ? FOCAL_ADJUSTMENT_SWITCH :
            scale ? FOCAL_ADJUSTMENT_SCALE : FOCAL_ADJUSTMENT_CHOICES,
        .count = toggle ? 2 : scale ? 9 : index == LONG_ROW ? LONG_CHOICES : 3,
        .current = app.current[index], .zero = scale ? 4 : 0,
        .changed = app.current[index] != (scale ? 4 : 0),
    };
}

static void choice(const void *context, uint32_t index, uint32_t value,
                   struct Focal_ResolvedArtwork *out)
{
    (void)context;
    ++app.choice_reads[index];
    out->kind = FOCAL_ARTWORK_CAPTION;
    if (app.revision_labels && index == 2 && app.geometry_revision == 0 && value == 0)
        strcpy(out->text.utf8, "UNVERSIONED WIDE");
    else if (app.revision_labels && index == 2 && value == 0)
        snprintf(out->text.utf8, sizeof out->text.utf8, "REVISION %u",
                 (unsigned int)app.geometry_revision);
    else if (index == LONG_ROW) snprintf(out->text.utf8, sizeof out->text.utf8, "F%u", (unsigned int)value);
    else if (index == 6) strcpy(out->text.utf8, value ? "ON" : "OFF");
    else strcpy(out->text.utf8, index % 2 ? levels[value] : effects[value]);
}

static void focused(void *context, uint32_t index)
{
    (void)context;
    app.focused = index;
    ++app.revision;
}

static void set(void *context, uint32_t index, uint32_t value)
{
    (void)context;
    ++app.sets;
    if (app.refuses) return;
    app.current[index] = (uint16_t)value;
    ++app.revision;
}

static const struct Focal_AdjustmentSource source = {.row = row, .choice = choice};
static const struct Focal_AdjustmentDelegate delegate = {.focused = focused, .set = set};

static void screen(const void *props)
{
    (void)props;
    FOCAL_THEME(&Focal_Theme_x100vi) {
        FOCAL_ADJUSTMENT_LIST(.id = CLAY_ID("adjust").id, .source = &source,
                              .delegate = &delegate, .count = ROWS,
                              .preferred = app.focused,
                              .geometry_revision = app.geometry_revision,
                              .options = app.inert ? FOCAL_ADJUSTMENT_INERT : 0);
    }
}

/* ---- Helpers ----------------------------------------------------------- */

static void (*test_screen)(const void *) = screen;

/* While glyphs are missing, text measures with a wide estimate. */
static int glyphs_missing, glyph_estimates;

static Clay_Dimensions measure(Clay_StringSlice slice, Clay_TextElementConfig *config,
                               void *glyphs)
{
    Clay_Dimensions size = Focal_LayerLayout_measureGlyphs(slice, config, glyphs);
    if (glyphs_missing) {
        ++glyph_estimates;
        size.width *= 1.5f;
    }
    return size;
}

static int estimated(void *glyphs)
{
    (void)glyphs;
    return glyph_estimates;
}

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {
        .measure = measure, .measure_context = &glyph_marker,
        .pass_begin = Focal_layoutPassBegin, .estimated = estimated};
    uint16_t root;
    if (ui) Focal_reset(ui);
    glyphs_missing = glyph_estimates = 0;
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
    for (unsigned int i = 1; i < ROWS; i += 2) app.current[i] = 4;
    app.revision = 1;
    app.geometry_revision = 1;
    test_screen = screen;
    return !Focal_error(ui);
}

/* As the runtime does, each frame step wakes frame work. */
static int frame(void)
{
    Focal_signal(ui, FM_FOCAL_CHANGE_FRAME);
    const int drawn = Focal_frame(ui, test_screen, &app, app.revision, now);
    return Focal_animationHostDraw(ui, &tree, now) || drawn;
}

static void present(void)
{
    const struct Focal_FramePass *pass = Focal_captureFrame(ui);
    Focal_frameDrawn(ui, pass->sequence);
    Focal_framePresented(ui, (uint32_t)now);
    (void)Focal_captureFrame(ui);
}

static void settle(void)
{
    int frames = 0, drawn;
    do {
        now += 16;
        drawn = frame();
        present();
    } while ((drawn || Focal_pending(ui) || Focal_presentationAwaited(ui)) && ++frames < 600);
}

static int key(uint8_t kind, uint8_t direction, int16_t amount)
{
    struct Focal_Event event;
    memset(&event, 0, sizeof event);
    event.kind = kind;
    event.direction = direction;
    event.amount = amount;
    event.time_ms = now;
    return Focal_dispatch(ui, &event);
}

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
    struct Focal_TouchReport *report;
    struct Focal_TouchFrame input;
    struct Focal_Event event;
    if (touch_count >= TOUCH_CAPACITY) return;
    report = &touch_reports[touch_count++];
    memset(report, 0, sizeof *report);
    report->time = (uint32_t)(now * CLOCK_PER_MS);
    report->time_ms = now;
    report->x = x;
    report->y = y;
    report->phase = phase;
    report->timed = 1;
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
    touch_count = touch_next = 0;
}

/* A finger from (x0, y0) to (x1, y1) over `steps` reports `step_ms` apart,
 * then lifted `hold_ms` after the last (8 ms without a hold). */
static void drag(float x0, float y0, float x1, float y1, int steps, double step_ms,
                 double hold_ms)
{
    touch(FOCAL_TOUCH_BEGAN, x0, y0);
    for (int i = 1; i <= steps; ++i) {
        now += step_ms;
        touch(FOCAL_TOUCH_MOVED, x0 + (x1 - x0) * (float)i / (float)steps,
              y0 + (y1 - y0) * (float)i / (float)steps);
        frame();
        present();
    }
    now += hold_ms > 0.0 ? hold_ms : 8.0;
    touch(FOCAL_TOUCH_ENDED, x1, y1);
    settle();
}

static float row_center(uint32_t index)
{
    const float height = Focal_Row_height(&Focal_Theme_x100vi, HEIGHT);
    return ((float)index + 0.5f) * height;
}

static unsigned int display_text_alpha(const char *expected)
{
    const unsigned int length = (unsigned int)strlen(expected);
    unsigned int alpha = 0;
    for (unsigned int layer = 0; layer < LAYERS; ++layer) {
        const struct Focal_DLSpan span = layers[layer].model.content;
        for (uint32_t i = 0; i < span.count; ++i) {
            const struct Focal_DLItem *item = &items[span.first + i];
            const uint32_t offset = FOCAL_DL_TEXT_OFFSET(item->arg);
            if (FOCAL_DL_OP(item) != FOCAL_DL_TEXT ||
                FOCAL_DL_TEXT_LENGTH(item->arg) != length || offset + length > TEXT_BYTES ||
                memcmp(text + offset, expected, length)) continue;
            const unsigned int item_alpha = item->rgba >> 24;
            if (item_alpha > alpha) alpha = item_alpha;
        }
    }
    return alpha;
}

static int has_choice_focus_outline(void)
{
    for (unsigned int layer = 0; layer < LAYERS; ++layer) {
        const struct Focal_DLSpan span = layers[layer].model.content;
        for (uint32_t i = 0; i < span.count; ++i) {
            const struct Focal_DLItem *item = &items[span.first + i];
            if (FOCAL_DL_OP(item) == FOCAL_DL_BORDER &&
                (item->rgba & 0x00ffffffu) == 0x00ffffffu && item->rgba >> 24 > 127u &&
                item->w >= 200 * FOCAL_DL_SUBPIXEL &&
                item->h >= 40 * FOCAL_DL_SUBPIXEL) return 1;
        }
    }
    return 0;
}

/* ---- Checks ------------------------------------------------------------ */

UTEST(material, glass_effects_can_be_disabled_independently)
{
    struct Focal_MaterialOptions options = Focal_Theme_x100vi.material;
    const struct Focal_Material normal = Focal_Material_surface(options, FOCAL_SURFACE_CHIP);
    ASSERT_LT(normal.fill.a, 255.0f);
    ASSERT_GT(normal.top_line.a, 0.0f);

    options.disabled_glass_effects = FOCAL_GLASS_TRANSLUCENCY;
    struct Focal_Material surface = Focal_Material_surface(options, FOCAL_SURFACE_CHIP);
    EXPECT_EQ(255.0f, surface.fill.a);
    EXPECT_EQ(normal.top_line.a, surface.top_line.a);

    options.disabled_glass_effects = FOCAL_GLASS_GLINT;
    surface = Focal_Material_surface(options, FOCAL_SURFACE_CHIP);
    EXPECT_EQ(normal.fill.a, surface.fill.a);
    EXPECT_EQ(0.0f, surface.top_line.a);

    options.disabled_glass_effects = FOCAL_GLASS_EFFECTS;
    surface = Focal_Material_surface(options, FOCAL_SURFACE_CHIP);
    EXPECT_EQ(255.0f, surface.fill.a);
    EXPECT_EQ(0.0f, surface.top_line.a);
}

UTEST(material, glass_quality_keeps_the_effect_mask)
{
    struct Focal_MaterialOptions options = Focal_Theme_x100vi.material;
    EXPECT_EQ(1.0f, Focal_Material_glassQuality(options));
    options.disabled_glass_effects = FOCAL_GLASS_GLINT;

    Focal_Material_setGlassQuality(&options, 0.42f);
    EXPECT_NEAR(0.42f, Focal_Material_glassQuality(options), 0.00001);
    Focal_Material_setGlassQuality(&options, -1);
    EXPECT_EQ(0.0f, Focal_Material_glassQuality(options));
    Focal_Material_setGlassQuality(&options, 2);
    EXPECT_EQ(1.0f, Focal_Material_glassQuality(options));
    EXPECT_EQ(FOCAL_GLASS_GLINT, options.disabled_glass_effects);
}

UTEST(adjustment_list, choice_shows_neighbor_words_and_focus_outline)
{
    ASSERT_TRUE(setup());
    settle();
    EXPECT_GT(display_text_alpha("WEAK"), 0u);
    EXPECT_TRUE(has_choice_focus_outline());
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(adjustment_list, changing_a_group_heading_keeps_the_other_control)
{
    ASSERT_TRUE(setup());
    settle();
    const unsigned int heading_before = app.choice_reads[2];
    const unsigned int continuation_before = app.choice_reads[3];
    ASSERT_GT(continuation_before, 0u);
    app.current[2] = 1;
    ++app.revision;
    settle();
    EXPECT_GT(app.choice_reads[2], heading_before);
    EXPECT_EQ(continuation_before, app.choice_reads[3]);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(adjustment_list, choice_geometry_is_cached_until_its_revision_changes)
{
    ASSERT_TRUE(setup());
    app.revision_labels = 1;
    settle();
    const unsigned int initial_reads = app.choice_reads[2];
    ASSERT_GT(initial_reads, 3u);

    /* Live value changes redraw the strip but keep its option geometry. */
    app.current[2] = 1;
    ++app.revision;
    ASSERT_TRUE(frame());
    EXPECT_EQ(initial_reads + 3u, app.choice_reads[2]);

    /* An explicit provider revision refreshes every option descriptor. */
    ++app.geometry_revision;
    ++app.revision;
    ASSERT_TRUE(frame());
    EXPECT_EQ(initial_reads + 9u, app.choice_reads[2]);
    EXPECT_GT(display_text_alpha("REVISION 2"), 0u);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(adjustment_list, zero_geometry_revision_remeasures_on_every_layout)
{
    ASSERT_TRUE(setup());
    app.geometry_revision = 0;
    ++app.revision;
    settle();
    const unsigned int before = app.choice_reads[2];

    app.current[2] = 1;
    ++app.revision;
    settle();
    EXPECT_GT(app.choice_reads[2], before + 3u);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(adjustment_list, geometry_revision_round_trip_refreshes_inert_row)
{
    ASSERT_TRUE(setup());
    app.revision_labels = 1;
    app.inert = 1;
    ++app.revision;
    settle();
    unsigned int reads = app.choice_reads[2];

    app.geometry_revision = 0;
    ++app.revision;
    ASSERT_TRUE(frame());
    EXPECT_TRUE(app.choice_reads[2] >= reads + 5u && app.choice_reads[2] <= reads + 6u);
    EXPECT_GT(display_text_alpha("UNVERSIONED WIDE"), 0u);
    reads = app.choice_reads[2];

    app.geometry_revision = 1;
    ++app.revision;
    ASSERT_TRUE(frame());
    EXPECT_TRUE(app.choice_reads[2] >= reads + 5u && app.choice_reads[2] <= reads + 6u);
    EXPECT_GT(display_text_alpha("REVISION 1"), 0u);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(adjustment_list, keys_move_rows_and_step_values)
{
    ASSERT_TRUE(setup());
    settle();
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN, 0));
    settle();
    EXPECT_EQ(1u, app.focused);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    settle();
    EXPECT_EQ(5, app.current[1]);
    EXPECT_TRUE(key(FOCAL_ADJUST, 0, -3));
    settle();
    EXPECT_EQ(2, app.current[1]);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_UP, 0));
    settle();
    EXPECT_EQ(0u, app.focused);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT, 0));
    settle();
    EXPECT_EQ(0, app.current[0]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* Frames drawn until the screen comes to rest. */
static int frames_until_idle(void)
{
    int frames = 0, drawn;
    do {
        now += 16;
        drawn = frame();
        present();
        frames += drawn != 0;
    } while ((drawn || Focal_pending(ui) || Focal_presentationAwaited(ui)) && frames < 600);
    return frames;
}

/* A value stepped by keys slides the scale or strip to it over several
 * frames, as a drag does, and chooses nothing on the way. */
UTEST(adjustment_list, key_steps_slide_without_choosing_on_the_way)
{
    ASSERT_TRUE(setup());
    settle();
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN, 0));
    settle();
    int sets = app.sets;
    EXPECT_TRUE(key(FOCAL_ADJUST, 0, -3));
    EXPECT_GT(frames_until_idle(), 4);
    EXPECT_EQ(sets + 1, app.sets);
    EXPECT_EQ(1, app.current[1]);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_UP, 0));
    settle();
    sets = app.sets;
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    EXPECT_GT(frames_until_idle(), 4);
    EXPECT_EQ(sets + 1, app.sets);
    EXPECT_EQ(1, app.current[0]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* Dragging a scale left by two steps' spacing and holding still before
 * lifting raises it by two; the row under the finger takes focus. */
UTEST(adjustment_list, drag_moves_a_scale_under_the_needle)
{
    ASSERT_TRUE(setup());
    settle();
    const float spacing = Focal_Theme_x100vi.dial.unnamed_spacing;
    drag(200.0f, row_center(1), 200.0f - 2.0f * spacing, row_center(1), 12, 16.0, 80.0);
    EXPECT_EQ(1u, app.focused);
    EXPECT_EQ(6, app.current[1]);
    drag(150.0f, row_center(1), 150.0f + 3.0f * spacing, row_center(1), 12, 16.0, 80.0);
    EXPECT_EQ(3, app.current[1]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A quick swipe carries the scale on past where the finger lifted. */
UTEST(adjustment_list, swipe_carries_on)
{
    ASSERT_TRUE(setup());
    settle();
    const float spacing = Focal_Theme_x100vi.dial.unnamed_spacing;
    drag(220.0f, row_center(1), 220.0f - spacing, row_center(1), 4, 8.0, 0.0);
    EXPECT_GT(app.current[1], 5);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A tap at a strip's far end chooses its last choice. */
UTEST(adjustment_list, tap_chooses)
{
    ASSERT_TRUE(setup());
    settle();
    touch(FOCAL_TOUCH_BEGAN, 265.0f, row_center(2));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 265.0f, row_center(2));
    settle();
    EXPECT_EQ(2u, app.focused);
    EXPECT_EQ(2, app.current[2]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A tapped choice slides into place over several frames. */
UTEST(adjustment_list, tapped_choice_slides_into_place)
{
    ASSERT_TRUE(setup());
    settle();
    touch(FOCAL_TOUCH_BEGAN, 265.0f, row_center(2));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 265.0f, row_center(2));
    EXPECT_GT(frames_until_idle(), 4);
    EXPECT_EQ(2, app.current[2]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A tap on a scale focuses its row and steps it one toward the tapped side. */
UTEST(adjustment_list, scale_tap_focuses_and_steps)
{
    ASSERT_TRUE(setup());
    settle();
    const int before = app.current[1];
    touch(FOCAL_TOUCH_BEGAN, 250.0f, row_center(1));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 250.0f, row_center(1));
    EXPECT_GT(frames_until_idle(), 4);
    EXPECT_EQ(1u, app.focused);
    EXPECT_EQ(before + 1, app.current[1]);
    touch(FOCAL_TOUCH_BEGAN, 110.0f, row_center(1));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 110.0f, row_center(1));
    settle();
    EXPECT_EQ(before, app.current[1]);
    EXPECT_EQ(0, Focal_error(ui));
}

static void tap(float x, float y)
{
    touch(FOCAL_TOUCH_BEGAN, x, y);
    now += 60;
    touch(FOCAL_TOUCH_ENDED, x, y);
    settle();
}

/* The first tap on a scale steps it wherever its value starts, the step
 * beside 0 included. */
UTEST(adjustment_list, first_scale_tap_steps_from_any_value)
{
    for (uint16_t start = 0; start < 9; ++start) {
        for (int right = 0; right < 2; ++right) {
            const int wanted = right ? (start < 8 ? start + 1 : 8) : (start ? start - 1 : 0);
            ASSERT_TRUE(setup());
            app.current[1] = start;
            settle();
            tap(right ? 250.0f : 110.0f, row_center(1));
            EXPECT_EQ(wanted, app.current[1]);
            EXPECT_EQ(wanted != start, app.sets);
        }
    }
    EXPECT_EQ(0, Focal_error(ui));
}

/* A step the app refused is asked for again by the next tap. */
UTEST(adjustment_list, scale_tap_asks_again_after_a_refusal)
{
    ASSERT_TRUE(setup());
    settle();
    app.refuses = 1;
    tap(250.0f, row_center(1));
    EXPECT_EQ(1, app.sets);
    EXPECT_EQ(4, app.current[1]);
    app.refuses = 0;
    tap(250.0f, row_center(1));
    EXPECT_EQ(2, app.sets);
    EXPECT_EQ(5, app.current[1]);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(adjustment_list, switch_tap_chooses_a_segment)
{
    ASSERT_TRUE(setup());
    settle();
    touch(FOCAL_TOUCH_BEGAN, 220.0f, row_center(6));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 220.0f, row_center(6));
    settle();
    EXPECT_EQ(6u, app.focused);
    EXPECT_EQ(1, app.current[6]);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(adjustment_list, switch_keys_step_its_options)
{
    ASSERT_TRUE(setup());
    app.focused = 6;
    ++app.revision;
    settle();
    EXPECT_EQ(6u, app.focused);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    settle();
    EXPECT_EQ(1, app.current[6]);
    EXPECT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT, 0));
    settle();
    EXPECT_EQ(0, app.current[6]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* The shared choice dial follows a horizontal drag and uses 0.7-step
 * hysteresis before asking the list to change its value. */
UTEST(adjustment_list, strip_drag_steps_choices)
{
    ASSERT_TRUE(setup());
    settle();
    drag(180.0f, row_center(0), 165.0f, row_center(0), 6, 16.0, 80.0);
    EXPECT_EQ(0, app.current[0]);
    drag(180.0f, row_center(0), 130.0f, row_center(0), 10, 16.0, 80.0);
    EXPECT_GT(app.current[0], 0);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A fast horizontal release coasts and settles on a choice. */
UTEST(adjustment_list, strip_swipe_coasts)
{
    ASSERT_TRUE(setup());
    settle();
    drag(180.0f, row_center(0), 120.0f, row_center(0), 4, 8.0, 0.0);
    EXPECT_GT(app.current[0], 0);
    EXPECT_EQ(0, Focal_error(ui));
}

/* ---- Motion moves layers; layout follows the step ---------------------- */

/* What the screen shows: every painting item with its box on screen, cut to
 * its clips, in subpixels, in draw order. Items cut away entirely or fully
 * transparent show nothing and are left out. */
#define SHOWN_MAX 1024u
struct shown {
    uint8_t op;
    int32_t x0, y0, x1, y1;
    uint32_t rgba, arg;
    char text[32];
};
struct shown_list {
    struct shown items[SHOWN_MAX];
    unsigned int count;
    int overflow, scaled;
};

static void show_layer(struct shown_list *out, uint16_t index, float x, float y,
                       const int32_t clip_in[4]);

static int32_t sub(float value)
{
    const float scaled = value * (float)FOCAL_DL_SUBPIXEL;
    return (int32_t)(scaled + (scaled < 0.0f ? -0.5f : 0.5f));
}

static void cut(int32_t box[4], const int32_t clip[4])
{
    if (box[0] < clip[0]) box[0] = clip[0];
    if (box[1] < clip[1]) box[1] = clip[1];
    if (box[2] > clip[2]) box[2] = clip[2];
    if (box[3] > clip[3]) box[3] = clip[3];
}

static void show_item(struct shown_list *out, const struct Focal_DLItem *item,
                      float x, float y, const int32_t clip[4])
{
    const enum Focal_DLOp op = FOCAL_DL_OP(item);
    int32_t box[4] = {sub(x) + item->x, sub(y) + item->y,
                      sub(x) + item->x + item->w, sub(y) + item->y + item->h};
    cut(box, clip);
    if (box[2] <= box[0] || box[3] <= box[1]) return;
    if (op != FOCAL_DL_CUSTOM && op != FOCAL_DL_IMAGE && op != FOCAL_DL_GRADIENT &&
        item->rgba >> 24 == 0) return;
    if (out->count == SHOWN_MAX) { out->overflow = 1; return; }
    struct shown *shown = &out->items[out->count++];
    memset(shown, 0, sizeof *shown);
    shown->op = (uint8_t)op;
    memcpy(&shown->x0, box, sizeof box);
    shown->rgba = op == FOCAL_DL_CUSTOM ? 0 : item->rgba;
    shown->arg = op == FOCAL_DL_CUSTOM || op == FOCAL_DL_TEXT ? 0 : item->arg;
    if (op == FOCAL_DL_TEXT) {
        unsigned int length = FOCAL_DL_TEXT_LENGTH(item->arg);
        if (length >= sizeof shown->text) length = sizeof shown->text - 1u;
        memcpy(shown->text, text + FOCAL_DL_TEXT_OFFSET(item->arg), length);
    }
}

static void show_child(struct shown_list *out, uint16_t child, float x, float y,
                       const int32_t clip[4])
{
    const struct Focal_LayerModel *layer = &layers[child].model;
    if (layer->flags & FOCAL_LAYER_HIDDEN || layer->opacity <= 0.0f) return;
    if (layer->scale_x != 1.0f || layer->scale_y != 1.0f) out->scaled = 1;
    show_layer(out, child, x + layer->frame_x + layer->position_x,
               y + layer->frame_y + layer->position_y, clip);
}

/* `x`, `y`: the layer's frame's top-left on screen. */
static void show_layer(struct shown_list *out, uint16_t index, float x, float y,
                       const int32_t clip_in[4])
{
    const struct Focal_LayerModel *layer = &layers[index].model;
    int32_t clips[16][4];
    unsigned int depth = 0;
    memcpy(clips[0], clip_in, sizeof clips[0]);
    if (layer->flags & FOCAL_LAYER_MASKS_TO_BOUNDS) {
        const int32_t frame[4] = {sub(x), sub(y), sub(x + layer->width), sub(y + layer->height)};
        cut(clips[0], frame);
    }
    const int32_t *own = clips[0];
    const float content_x = x - layer->bounds_origin_x, content_y = y - layer->bounds_origin_y;
    for (uint32_t i = 0; i < layer->content.count; ++i) {
        const struct Focal_DLItem *item = &items[layer->content.first + i];
        const int framed = (item->op & FOCAL_DL_IN_FRAME) != 0;
        const float ix = framed ? x : content_x, iy = framed ? y : content_y;
        switch (FOCAL_DL_OP(item)) {
        case FOCAL_DL_CLIP_PUSH: {
            if (depth + 1u >= 16u) { out->overflow = 1; return; }
            int32_t box[4] = {sub(ix) + item->x, sub(iy) + item->y,
                              sub(ix) + item->x + item->w, sub(iy) + item->y + item->h};
            cut(box, clips[depth]);
            memcpy(clips[++depth], box, sizeof box);
            break;
        }
        case FOCAL_DL_CLIP_POP:
            if (depth) --depth;
            break;
        case FOCAL_DL_SUBLAYER:
            if (item->arg < LAYERS && layers[item->arg].model.parent == index &&
                layers[item->arg].model.flags & FOCAL_LAYER_INLINE)
                show_child(out, (uint16_t)item->arg, content_x, content_y, clips[depth]);
            break;
        case FOCAL_DL_HIT:
        case FOCAL_DL_FOCUS:
            break;
        default:
            show_item(out, item, ix, iy, clips[depth]);
        }
    }
    for (uint16_t child = layer->first_child; child != FOCAL_LAYER_NONE && child < LAYERS;
         child = layers[child].model.next_sibling)
        if (!(layers[child].model.flags & FOCAL_LAYER_INLINE))
            show_child(out, child, content_x, content_y, own);
}

static void shown_now(struct shown_list *out)
{
    const int32_t screen[4] = {0, 0, sub(WIDTH), sub(HEIGHT)};
    out->count = 0;
    out->overflow = out->scaled = 0;
    show_layer(out, 0, 0.0f, 0.0f, screen);
}

static int same_shown(const struct shown_list *a, const struct shown_list *b)
{
    if (a->overflow || b->overflow || a->count != b->count) return 0;
    for (unsigned int i = 0; i < a->count; ++i)
        if (memcmp(&a->items[i], &b->items[i], sizeof a->items[i])) {
            printf("shown item %u differs: op %u (%d,%d)-(%d,%d) %08x %08x \"%s\""
                   " against op %u (%d,%d)-(%d,%d) %08x %08x \"%s\"\n", i,
                   a->items[i].op, (int)a->items[i].x0, (int)a->items[i].y0,
                   (int)a->items[i].x1, (int)a->items[i].y1, (unsigned int)a->items[i].rgba,
                   (unsigned int)a->items[i].arg, a->items[i].text,
                   b->items[i].op, (int)b->items[i].x0, (int)b->items[i].y0,
                   (int)b->items[i].x1, (int)b->items[i].y1, (unsigned int)b->items[i].rgba,
                   (unsigned int)b->items[i].arg, b->items[i].text);
            return 0;
        }
    return 1;
}

static struct shown_list shown_moved, shown_fresh;

/* Frames of one motion: how many ran, how many laid anything out, and the
 * layout passes run in frames whose step did not change. */
struct motion_count {
    unsigned int frames, layout_frames, passes, steps, stray_passes;
};

/* Runs frames until the screen rests, counting layout passes against the
 * row's value changes. The step a frame chooses is laid out on the next
 * frame; the frame that brings the control to rest lays out once, for the
 * look at rest. */
static struct motion_count run_motion(uint32_t row)
{
    struct motion_count count = {0};
    int drawn, changed_before = 0;
    unsigned int value = app.current[row];
    do {
        const uint32_t passes = Focal_layoutPasses(ui);
        now += 16;
        drawn = frame();
        present();
        const uint32_t ran = Focal_layoutPasses(ui) - passes;
        const int changed = app.current[row] != value;
        value = app.current[row];
        count.frames += drawn != 0;
        count.passes += ran;
        count.steps += changed;
        if (ran) ++count.layout_frames;
        const int resting = !Focal_pending(ui);
        if (ran && !changed && !changed_before && !resting) count.stray_passes += ran;
        changed_before = changed;
    } while ((drawn || Focal_pending(ui) || Focal_presentationAwaited(ui)) && count.frames < 600);
    return count;
}

/* Lays the list out afresh with the row at `value` and focused, as a
 * screen opened at that value shows it. */
static int shown_fresh_at(uint32_t row, uint16_t value)
{
    if (!setup()) return 0;
    app.current[row] = value;
    app.focused = row;
    ++app.revision;
    settle();
    shown_now(&shown_fresh);
    return 1;
}

/* A swipe on a scale coasts across several steps, then settles. Its frames
 * only move the scale's layer: layout runs when the value changes and once
 * at rest, and the scale at rest is what a fresh layout at its value
 * draws. */
UTEST(motion_layers, scale_coast_lays_out_only_when_the_step_changes)
{
    ASSERT_TRUE(setup());
    settle();
    const float spacing = Focal_Theme_x100vi.dial.unnamed_spacing;
    touch(FOCAL_TOUCH_BEGAN, 220.0f, row_center(1));
    for (int i = 1; i <= 4; ++i) {
        now += 8;
        touch(FOCAL_TOUCH_MOVED, 220.0f - spacing * (float)i / 4.0f, row_center(1));
        frame();
        present();
    }
    now += 8;
    touch(FOCAL_TOUCH_ENDED, 220.0f - spacing, row_center(1));
    const struct motion_count count = run_motion(1);
    printf("scale coast: %u frames, %u with layout, %u passes, %u steps\n",
           count.frames, count.layout_frames, count.passes, count.steps);
    EXPECT_GE(count.steps, 2u);
    EXPECT_GT(count.frames, count.layout_frames + 4u);
    EXPECT_EQ(0u, count.stray_passes);
    const uint16_t value = app.current[1];
    EXPECT_GT(value, 5);
    shown_now(&shown_moved);
    EXPECT_FALSE(shown_moved.scaled);
    ASSERT_TRUE(shown_fresh_at(1, value));
    EXPECT_TRUE(same_shown(&shown_moved, &shown_fresh));
    EXPECT_EQ(0, Focal_error(ui));
}

/* Let go between steps, a scale settles onto the held one without laying
 * out until it rests. */
UTEST(motion_layers, scale_settle_lays_out_only_at_rest)
{
    ASSERT_TRUE(setup());
    settle();
    const float spacing = Focal_Theme_x100vi.dial.unnamed_spacing;
    drag(220.0f, row_center(1), 220.0f - spacing * 1.4f, row_center(1), 12, 16.0, 80.0);
    /* drag() ran the settle to rest: run it again to count it. */
    ASSERT_TRUE(setup());
    settle();
    touch(FOCAL_TOUCH_BEGAN, 220.0f, row_center(1));
    for (int i = 1; i <= 12; ++i) {
        now += 16;
        touch(FOCAL_TOUCH_MOVED, 220.0f - spacing * 1.4f * (float)i / 12.0f, row_center(1));
        frame();
        present();
    }
    now += 80;
    touch(FOCAL_TOUCH_ENDED, 220.0f - spacing * 1.4f, row_center(1));
    const struct motion_count count = run_motion(1);
    printf("scale settle: %u frames, %u with layout, %u passes, %u steps\n",
           count.frames, count.layout_frames, count.passes, count.steps);
    EXPECT_GT(count.frames, 4u);
    EXPECT_EQ(0u, count.steps);
    EXPECT_EQ(0u, count.stray_passes);
    EXPECT_LE(count.layout_frames, 1u);
    EXPECT_EQ(5, app.current[1]);
    shown_now(&shown_moved);
    ASSERT_TRUE(shown_fresh_at(1, app.current[1]));
    EXPECT_TRUE(same_shown(&shown_moved, &shown_fresh));
    EXPECT_EQ(0, Focal_error(ui));
}

/* A swipe on a choice strip coasts across its choices: the cells' layer
 * moves and the plate's stretches, and layout follows the choice. */
UTEST(motion_layers, strip_coast_lays_out_only_when_the_choice_changes)
{
    ASSERT_TRUE(setup());
    app.focused = LONG_ROW;
    ++app.revision;
    settle();
    touch(FOCAL_TOUCH_BEGAN, 220.0f, row_center(LONG_ROW));
    for (int i = 1; i <= 4; ++i) {
        now += 8;
        touch(FOCAL_TOUCH_MOVED, 220.0f - 60.0f * (float)i / 4.0f, row_center(LONG_ROW));
        frame();
        present();
    }
    now += 8;
    touch(FOCAL_TOUCH_ENDED, 160.0f, row_center(LONG_ROW));
    const struct motion_count count = run_motion(LONG_ROW);
    printf("strip coast: %u frames, %u with layout, %u passes, %u steps\n",
           count.frames, count.layout_frames, count.passes, count.steps);
    EXPECT_GE(count.steps, 2u);
    EXPECT_GT(count.frames, count.layout_frames + 4u);
    EXPECT_EQ(0u, count.stray_passes);
    const uint16_t value = app.current[LONG_ROW];
    shown_now(&shown_moved);
    EXPECT_FALSE(shown_moved.scaled);
    ASSERT_TRUE(shown_fresh_at(LONG_ROW, value));
    EXPECT_TRUE(same_shown(&shown_moved, &shown_fresh));
    EXPECT_EQ(0, Focal_error(ui));
}

/* A value stepped by keys glides the strip there: no layout until the
 * glide reaches the next choice. */
UTEST(motion_layers, strip_glide_lays_out_per_choice_passed)
{
    ASSERT_TRUE(setup());
    app.focused = LONG_ROW;
    ++app.revision;
    settle();
    app.current[LONG_ROW] = 1;
    ++app.revision;
    const struct motion_count count = run_motion(LONG_ROW);
    printf("strip glide: %u frames, %u with layout, %u passes\n",
           count.frames, count.layout_frames, count.passes);
    EXPECT_GT(count.frames, count.layout_frames + 4u);
    EXPECT_LE(count.layout_frames, 3u);
    shown_now(&shown_moved);
    ASSERT_TRUE(shown_fresh_at(LONG_ROW, 1));
    EXPECT_TRUE(same_shown(&shown_moved, &shown_fresh));
    EXPECT_EQ(0, Focal_error(ui));
}

/* ---- A strip shows the row's value ------------------------------------- */

/* Where the topmost layer drawing `caption` stands on screen, in pixels; -1
 * when none does. */
static float caption_left(const char *caption)
{
    const unsigned int length = (unsigned int)strlen(caption);
    float left = -1.0f, top = HEIGHT;
    for (unsigned int layer = 0; layer < LAYERS; ++layer) {
        const struct Focal_DLSpan span = layers[layer].model.content;
        for (uint32_t i = 0; i < span.count; ++i) {
            const struct Focal_DLItem *item = &items[span.first + i];
            if (FOCAL_DL_OP(item) != FOCAL_DL_TEXT || FOCAL_DL_TEXT_LENGTH(item->arg) != length ||
                memcmp(text + FOCAL_DL_TEXT_OFFSET(item->arg), caption, length)) continue;
            float x = (float)item->x / (float)FOCAL_DL_SUBPIXEL;
            float y = (float)item->y / (float)FOCAL_DL_SUBPIXEL;
            for (uint16_t at = (uint16_t)layer; at != FOCAL_LAYER_NONE;
                 at = layers[at].model.parent) {
                x += layers[at].model.frame_x + layers[at].model.position_x;
                y += layers[at].model.frame_y + layers[at].model.position_y;
            }
            if (y >= top) continue;
            left = x;
            top = y;
        }
    }
    return left;
}

/* Keep what is shown inside row `index`. */
static void keep_row(struct shown_list *list, uint32_t index)
{
    const float height = Focal_Row_height(&Focal_Theme_x100vi, HEIGHT);
    const int32_t top = sub((float)index * height), bottom = sub((float)(index + 1u) * height);
    unsigned int count = 0;
    for (unsigned int i = 0; i < list->count; ++i)
        if (list->items[i].y0 >= top && list->items[i].y1 <= bottom)
            list->items[count++] = list->items[i];
    list->count = count;
}

/* Row `index` looks as a fresh layout at its value does. */
static int shows_as_fresh(uint32_t index)
{
    const uint16_t value = app.current[index];
    shown_now(&shown_moved);
    if (!shown_fresh_at(index, value)) return 0;
    keep_row(&shown_moved, index);
    keep_row(&shown_fresh, index);
    return shown_fresh.count > 0 && same_shown(&shown_moved, &shown_fresh);
}

/* Pulled past its end and let go with speed, a strip moves back from where
 * the finger left it. */
UTEST(adjustment_list, strip_released_past_its_end_returns_from_there)
{
    ASSERT_TRUE(setup());
    settle();
    const float rest = caption_left("OFF");
    ASSERT_GT(rest, 0.0f);
    touch(FOCAL_TOUCH_BEGAN, 100.0f, row_center(0));
    for (int i = 1; i <= 10; ++i) {
        now += 16;
        touch(FOCAL_TOUCH_MOVED, 100.0f + 25.0f * (float)i, row_center(0));
        frame();
        present();
    }
    float previous = caption_left("OFF");
    const float released = previous;
    EXPECT_GT(released, rest + 40.0f);
    now += 8;
    touch(FOCAL_TOUCH_ENDED, 350.0f, row_center(0));
    for (int i = 0; i < 30; ++i) {
        now += 16;
        frame();
        present();
        const float left = caption_left("OFF");
        /* The 200 ms ease-out's fastest frame covers under a quarter. */
        EXPECT_LT(fabsf(left - previous), 0.25f * (released - rest));
        previous = left;
    }
    EXPECT_NEAR(rest, previous, 0.01f);
    EXPECT_EQ(0, app.current[0]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* The app keeps its value: the strip goes back to it. */
UTEST(adjustment_list, strip_returns_from_a_refused_choice)
{
    ASSERT_TRUE(setup());
    app.focused = 2;
    ++app.revision;
    settle();
    app.refuses = 1;
    touch(FOCAL_TOUCH_BEGAN, 265.0f, row_center(2));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 265.0f, row_center(2));
    settle();
    EXPECT_EQ(1, app.sets);
    EXPECT_EQ(0, app.current[2]);
    EXPECT_TRUE(shows_as_fresh(2));
    /* The same choice can be asked for again. */
    app.refuses = 0;
    app.sets = 0;
    touch(FOCAL_TOUCH_BEGAN, 265.0f, row_center(2));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 265.0f, row_center(2));
    settle();
    EXPECT_EQ(1, app.sets);
    EXPECT_EQ(2, app.current[2]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A value the app sets while a finger holds the strip shows once it lets
 * go. */
UTEST(adjustment_list, strip_shows_a_value_set_during_a_drag)
{
    ASSERT_TRUE(setup());
    app.focused = 0;
    ++app.revision;
    settle();
    touch(FOCAL_TOUCH_BEGAN, 180.0f, row_center(0));
    for (int i = 1; i <= 3; ++i) {
        now += 16;
        touch(FOCAL_TOUCH_MOVED, 180.0f - 5.0f * (float)i, row_center(0));
        frame();
        present();
    }
    app.current[0] = 2;
    ++app.revision;
    now += 16;
    frame();
    present();
    now += 80;
    touch(FOCAL_TOUCH_ENDED, 165.0f, row_center(0));
    settle();
    EXPECT_EQ(2, app.current[0]);
    EXPECT_TRUE(shows_as_fresh(0));
    EXPECT_EQ(0, Focal_error(ui));
}

/* Widths measured before the glyphs arrived are not kept. */
UTEST(adjustment_list, strip_measures_again_once_its_glyphs_arrive)
{
    ASSERT_TRUE(setup());
    glyphs_missing = 1;
    settle();
    glyphs_missing = glyph_estimates = 0;
    Focal_invalidateMeasurements(ui);
    settle();
    EXPECT_TRUE(shows_as_fresh(0));
    EXPECT_EQ(0, Focal_error(ui));
}

/* A strip longer than two dozen choices still lays out its last ones: with
 * the 38th chosen, a tap at the far end lands on it, not on the 24th. */
UTEST(adjustment_list, long_strip_reaches_its_end)
{
    ASSERT_TRUE(setup());
    app.current[LONG_ROW] = LONG_CHOICES - 1u;
    ++app.revision;
    settle();
    touch(FOCAL_TOUCH_BEGAN, 265.0f, row_center(LONG_ROW));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 265.0f, row_center(LONG_ROW));
    settle();
    EXPECT_EQ(LONG_ROW, app.focused);
    EXPECT_EQ(LONG_CHOICES - 1u, app.current[LONG_ROW]);
    EXPECT_EQ(0, Focal_error(ui));
}

/* A vertical drag scrolls the column and changes nothing: a tap on the
 * icons afterwards focuses a row further down. */
UTEST(adjustment_list, vertical_drag_scrolls)
{
    ASSERT_TRUE(setup());
    settle();
    drag(200.0f, 400.0f, 200.0f, 200.0f, 12, 16.0, 80.0);
    EXPECT_EQ(0, app.sets);
    /* The column's pan is around the rows: focus stays where it was. */
    EXPECT_EQ(0u, app.focused);
    touch(FOCAL_TOUCH_BEGAN, 20.0f, row_center(1));
    now += 60;
    touch(FOCAL_TOUCH_ENDED, 20.0f, row_center(1));
    settle();
    EXPECT_GE(app.focused, 4u);
    EXPECT_EQ(0, app.sets);
    EXPECT_EQ(0, Focal_error(ui));
}


enum section_stop {
    FILM = 1, CURVE, COLOR,
    ICON, NAME, SAVE, SAVE_NEW, OPEN, GRAPH, SATURATION, HUE, WARMTH,
};

static uint32_t focused_cell, activated_cell, dragged_cell, leaves;
static uint8_t section_count;
enum { FOCUS_HUE_KEY = 7 };

static void section_cell(void *context, uint32_t cell, int focused)
{
    (void)context;
    if (focused) focused_cell = cell;
}

static int section_input(void *context, uint32_t stop, const struct Focal_Event *event,
                         uint32_t *next_stop)
{
    (void)context;
    (void)next_stop;
    if (event->kind == FOCAL_KEY && event->key == FOCUS_HUE_KEY) {
        Focal_SectionFrame_focus(CLAY_ID("frame").id, HUE);
        return 1;
    }
    if (event->kind != FOCAL_ACTIVATE) return 0;
    activated_cell = stop;
    return 1;
}

static void leave_frame(void *context)
{
    (void)context;
    ++leaves;
}

static int section_gesture(void *context, uint32_t stop, const struct Focal_Gesture *gesture)
{
    (void)context;
    if (stop != HUE || gesture->kind != FOCAL_GESTURE_PAN) return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_BEGIN) {
        const float dx = gesture->translation_x, dy = gesture->translation_y;
        return dx * dx > dy * dy;
    }
    if (gesture->phase == FOCAL_GESTURE_BEGAN) dragged_cell = stop;
    return 1;
}

static const struct Focal_SectionFrameRow film_rows[] = {
    {.cells = {ICON, NAME}, .height = 70, .widths = {57}, .gap = 8},
    {.cells = {SAVE, SAVE_NEW, OPEN}, .height = 70, .widths = {80, 0, 80}, .gap = 8},
};
static const struct Focal_SectionFrameRow curve_rows[] = {
    {.cells = {GRAPH}, .height = 230},
};
static const struct Focal_SectionFrameRow color_rows[] = {
    {.cells = {SATURATION}, .height = 65}, {.cells = {HUE}, .height = 65},
    {.cells = {WARMTH}, .height = 65},
};
static const struct Focal_SectionFrameSection frame_sections[] = {
    {.id = FILM, .entry = ICON, .rows = film_rows, .count = 2, .top = 8, .bottom = 14, .gap = 8},
    {.id = CURVE, .entry = GRAPH, .rows = curve_rows, .count = 1, .top = 10, .bottom = 14,
     .divider = 1},
    {.id = COLOR, .entry = SATURATION, .rows = color_rows, .count = 3, .top = 10, .bottom = 14, .gap = 6,
     .divider = 1},
};
static const struct Focal_SectionFrameDelegate frame_delegate = {
    .draw = section_cell, .input = section_input, .leave = leave_frame, .gesture = section_gesture,
};

static void section_screen(const void *props)
{
    (void)props;
    focused_cell = 0;
    FOCAL_THEME(&Focal_Theme_x100vi) {
        FOCAL_SECTION_FRAME(.id = CLAY_ID("frame").id, .sections = frame_sections,
                            .count = section_count, .initial_stop = ICON,
                            .fallback_stop = GRAPH, .fallback_section = CURVE,
                            .trailing_space = 300, .delegate = &frame_delegate);
    }
}

static int setup_sections(void)
{
    const int ready = setup();
    test_screen = section_screen;
    activated_cell = dragged_cell = leaves = 0;
    section_count = 3;
    return ready;
}

static void tap_at(float x, float y)
{
    touch(FOCAL_TOUCH_BEGAN, x, y);
    now += 60;
    touch(FOCAL_TOUCH_ENDED, x, y);
    settle();
}

UTEST(section_frame, native_focus_and_rail)
{
    ASSERT_TRUE(setup_sections());
    settle();
    EXPECT_EQ(ICON, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    settle();
    EXPECT_EQ(NAME, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN, 0));
    settle();
    EXPECT_EQ(SAVE_NEW, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    settle();
    EXPECT_EQ(OPEN, focused_cell);
    /* Up takes the stop above, in line with this one. */
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_UP, 0));
    settle();
    EXPECT_EQ(NAME, focused_cell);
    ASSERT_TRUE(key(FOCAL_BACK, 0, 0));
    settle();
    EXPECT_EQ(0u, focused_cell);
    ASSERT_TRUE(key(FOCAL_ADJUST, 0, 1));
    settle();
    EXPECT_EQ(0u, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN, 0));
    settle();
    EXPECT_EQ(0u, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_UP, 0));
    settle();
    EXPECT_EQ(0u, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    settle();
    EXPECT_EQ(GRAPH, focused_cell);
    ASSERT_TRUE(key(FOCAL_BACK, 0, 0));
    settle();
    ASSERT_TRUE(key(FOCAL_BACK, 0, 0));
    EXPECT_EQ(1u, leaves);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(section_frame, taps_and_scroll)
{
    ASSERT_TRUE(setup_sections());
    settle();
    tap_at(30, 146);
    EXPECT_EQ(0u, focused_cell);
    ASSERT_TRUE(key(FOCAL_ACTIVATE, 0, 0));
    settle();
    EXPECT_EQ(SATURATION, focused_cell);
    tap_at(210, 107);
    EXPECT_EQ(HUE, focused_cell);
    EXPECT_EQ(HUE, activated_cell);
    drag(210.0f, 370.0f, 210.0f, 130.0f, 12, 16.0, 80.0);
    EXPECT_EQ(HUE, focused_cell);
    EXPECT_EQ(HUE, activated_cell);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(section_frame, tap_reaches_a_rows_third_stop)
{
    ASSERT_TRUE(setup_sections());
    settle();
    tap_at(370, 120);
    EXPECT_EQ(OPEN, focused_cell);
    EXPECT_EQ(OPEN, activated_cell);
    EXPECT_EQ(0, Focal_error(ui));
}

UTEST(section_frame, horizontal_drag_focuses_stop_without_activating)
{
    ASSERT_TRUE(setup_sections());
    settle();
    tap_at(30, 146);
    drag(210.0f, 107.0f, 300.0f, 107.0f, 10, 16.0, 80.0);
    settle();
    EXPECT_EQ(HUE, focused_cell);
    EXPECT_EQ(HUE, dragged_cell);
    EXPECT_EQ(0u, activated_cell);
    EXPECT_EQ(0, Focal_error(ui));
}

static int app_key(unsigned int code)
{
    struct Focal_Event event;
    memset(&event, 0, sizeof event);
    event.kind = FOCAL_KEY;
    event.key = code;
    event.time_ms = now;
    return Focal_dispatch(ui, &event);
}

UTEST(section_frame, focused_stop_and_removed_section_follow_native_focus)
{
    ASSERT_TRUE(setup_sections());
    settle();
    ASSERT_TRUE(app_key(FOCUS_HUE_KEY));
    settle();
    EXPECT_EQ(HUE, focused_cell);

    section_count = 2;
    Focal_invalidate(ui);
    settle();
    EXPECT_EQ(GRAPH, focused_cell);

    section_count = 3;
    Focal_invalidate(ui);
    settle();
    ASSERT_TRUE(app_key(FOCUS_HUE_KEY));
    settle();
    EXPECT_EQ(HUE, focused_cell);
    ASSERT_TRUE(key(FOCAL_BACK, 0, 0));
    settle();
    section_count = 2;
    Focal_invalidate(ui);
    settle();
    EXPECT_EQ(0u, focused_cell);
    ASSERT_TRUE(key(FOCAL_ACTIVATE, 0, 0));
    settle();
    EXPECT_EQ(GRAPH, focused_cell);
    EXPECT_EQ(0, Focal_error(ui));
}

static void picker_item(void *context, unsigned int index, int focused, int current)
{
    (void)context;
    (void)current;
    if (focused) focused_cell = index;
}

static void picker_choice(void *context, unsigned int index)
{
    (void)context;
    activated_cell = index;
}

static void picker_screen(const void *props)
{
    (void)props;
    static const struct Focal_FlyOutPickerDelegate picker = {.draw = picker_item, .chosen = picker_choice};
    FOCAL_THEME(&Focal_Theme_x100vi) {
        FOCAL_FLY_OUT_PICKER(.count = 24, .columns = 6, .initial = 5, .current = 0,
                             .left = 452, .presented = 1, .delegate = &picker);
    }
}

UTEST(fly_out_picker, chooses_with_direction_keys_dial_and_touch)
{
    ASSERT_TRUE(setup());
    test_screen = picker_screen;
    settle();
    EXPECT_EQ(5u, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    settle();
    EXPECT_EQ(6u, focused_cell);
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_DOWN, 0));
    ASSERT_TRUE(key(FOCAL_ADJUST, 0, -1));
    settle();
    EXPECT_EQ(11u, focused_cell);
    ASSERT_TRUE(key(FOCAL_ACTIVATE, 0, 0));
    EXPECT_EQ(11u, activated_cell);
    /* Six 60-wide columns do not fit beside the column: the grid moves left
     * to 350, its first cell under (370, 30). */
    tap_at(370, 30);
    EXPECT_EQ(0u, activated_cell);
    EXPECT_EQ(0, Focal_error(ui));
}

static int shift[2];

static void shift_set(void *context, int red, int blue)
{
    (void)context;
    shift[0] = red;
    shift[1] = blue;
    ++app.revision;
}

static void shift_step(void *context, int red, int blue)
{
    red += shift[0];
    blue += shift[1];
    if (red >= -9 && red <= 9 && blue >= -9 && blue <= 9) shift_set(context, red, blue);
}

static void shift_screen(const void *props)
{
    (void)props;
    static const struct Focal_ShiftMapDelegate map = {.set = shift_set, .step = shift_step};
    FOCAL_THEME(&Focal_Theme_x100vi) {
        FOCAL_SHIFT_MAP(.red = shift[0], .blue = shift[1], .left = 24, .presented = 1,
                        .delegate = &map);
    }
}

/* Keys can arrive several to a layout: each moves the shift the app holds. */
UTEST(shift_map, every_key_counts_between_layouts)
{
    ASSERT_TRUE(setup());
    test_screen = shift_screen;
    shift[0] = shift[1] = 0;
    settle();
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT, 0));
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_LEFT, 0));
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_UP, 0));
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_UP, 0));
    EXPECT_EQ(-2, shift[0]);
    EXPECT_EQ(2, shift[1]);
    /* And back to what the last layout showed. */
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    EXPECT_EQ(0, shift[0]);
    settle();
    for (int i = 0; i < 12; ++i) ASSERT_TRUE(key(FOCAL_MOVE, FOCAL_RIGHT, 0));
    EXPECT_EQ(9, shift[0]);
    EXPECT_EQ(0, Focal_error(ui));
}

extern void line_check_screen(const void *context);
extern int line_check_draw(void);

UTEST(components, diagonal_line_submits_a_visible_translated_quad)
{
    ASSERT_TRUE(setup());
    test_screen = line_check_screen;
    settle();
    EXPECT_TRUE(line_check_draw());
    EXPECT_TRUE(!Focal_error(ui));
}

extern void line_check_thin(int x1, int y1, int x2, int y2);
extern int line_check_thin_draw(void);

/* FUNCTION (Fn) SETTING's line from a row to its button: one pixel wide at
 * every slant (#5286). */
UTEST(components, a_one_pixel_line_is_drawn_at_every_slant)
{
    static const int ends[][4] = {
        {20, 10, 220, 100}, {220, 100, 20, 10}, {200, 40, 60, 180},
        {60, 10, 90, 200}, {90, 200, 60, 10}, {20, 50, 220, 50}, {50, 20, 50, 220},
    };
    for (unsigned int i = 0; i < sizeof ends / sizeof ends[0]; ++i) {
        ASSERT_TRUE(setup());
        line_check_thin(ends[i][0], ends[i][1], ends[i][2], ends[i][3]);
        test_screen = line_check_screen;
        settle();
        EXPECT_TRUE_MSG(line_check_thin_draw(), "slant");
        EXPECT_TRUE(!Focal_error(ui));
    }
}

UTEST_MAIN()

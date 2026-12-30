/* What a frame costs, counted: for fixed scenes the toolkit steps frames at
 * the camera's 18 ms refresh, and each frame goes through the renderer's
 * steps for it (damage, the batch build, marking the tree drawn) as
 * runtime/renderer.c does. The counts are what the structural work in
 * PERFORMANCE.md is meant to lower: frames stepped per key, layout passes,
 * batch builds, builds of a frame with no damage, quads built again, and the
 * pixels damage covers. Each has a ceiling; a change that raises a count
 * past it fails here, and a change that lowers a count lowers its ceiling.
 *
 * Counts, not times: the camera's time for the same scenes is the emulator
 * and camera measurements PERFORMANCE.md names. */
#include "focal_lazy_list.h"
#include "focal_layer_gl.h"
#include "focal_scroll_view.h"
#include "focal_ui.h"
#include "animation_host.h"
#include "x70_glyphs.h"
#include "utest.h"
#include <stdio.h>
#include <stdlib.h>

#define WIDTH 720
#define HEIGHT 480
#define TITLE 48.0f
#define ROW 72.0f
#define ROWS 40u
#define REFRESH_MS 18u
#define LAYERS 96
#define ITEMS 4096
#define TEXT_BYTES 4096
#define ELEMENTS 512

static struct Focal_DLItem items[ITEMS];
static char text[TEXT_BYTES];
static struct Focal_Layer layers[LAYERS];
static struct Focal_DLSpan *compact[LAYERS];
static struct Focal_LayerMemo roots[LAYERS];
static struct Focal_Owner owners[LAYERS];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_UI *ui;
static struct x70_glyphs glyph_cache;
static struct Focal_LayerGL batch;
static uint32_t now = 1000;
static uint32_t revision = 1;

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

/* ---- The scene: a title over a list of rows, as a menu page is ---------- */

static struct Focal_ScrollViewStyle scroll_style = {
    5.0f, 3.0f, 36.0f, {255, 255, 255, 128}};

static float row_height(const void *context, uint32_t index)
{
    (void)context;
    (void)index;
    return ROW;
}

static void row(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {16, 16, 12, 12}, .childGap = 12,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = {24, 24, 26, 255}, .interactive = true}) {
        CLAY(CLAY_ID("icon"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(44), CLAY_SIZING_FIXED(44)}},
            .backgroundColor = {200, 200, 200, 255}}) {}
        CLAY_TEXT(CLAY_STRING("IMAGE QUALITY"), CLAY_TEXT_CONFIG({.fontSize = 28,
            .textColor = {255, 255, 255, 255}}));
        CLAY(CLAY_ID("space"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}}}) {}
        CLAY(CLAY_ID("value"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(60), CLAY_SIZING_FIXED(36)}},
            .backgroundColor = {90, 90, 96, 255}}) {}
    }
}

static void focus_bar(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("bar"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = {200, 30, 30, 96}}) {}
}

static struct Focal_FocusRequest list_focus;

static void page(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("page"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = {0, 0, 0, 255}}) {
        CLAY(CLAY_ID("title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(TITLE)}},
            .backgroundColor = {40, 40, 44, 255}}) {
            CLAY_TEXT(CLAY_STRING("SHOOTING MENU"), CLAY_TEXT_CONFIG({.fontSize = 28,
                .textColor = {255, 255, 255, 255}}));
        }
        FOCAL_SCROLL_VIEW(CLAY_ID("scroll"), &scroll_style,
                           .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
            (void)Focal_LazyList(CLAY_ID("rows"), &(struct Focal_LazyListProps){
                .count = ROWS, .row_length = row_height, .row = row,
                .focus_decoration = focus_bar, .focus_margin = 0,
                .focus = list_focus});
        }
    }
}

/* ---- One refresh, as the runtime and renderer take it -------------------- */

struct work {
    unsigned int frames;         /* toolkit frames stepped */
    unsigned int layout_passes;
    unsigned int builds;         /* batch builds */
    unsigned int idle_frames;    /* frames with no damage, which build nothing */
    unsigned int quads;          /* quads built, over every build */
    unsigned int damage_pixels;  /* pixels of the damage rectangles */
    unsigned int refreshes;      /* refreshes until nothing moves or waits */
    unsigned int table_slots;    /* Focal_frameWork.table_slots delta */
    unsigned int map_steps;      /* Focal_frameWork.map_steps delta */
};

static void draw(struct work *work)
{
    struct FM_Rect damage[32];
    const unsigned int count = Focal_LayerTree_damage(&tree, WIDTH, HEIGHT, damage, 0, 32);
    /* As the renderer: a frame with no damage builds nothing and records the
     * tree as drawn without recomposing it (PERFORMANCE.md, item 3). */
    if (!count) {
        Focal_LayerTree_drawnUnchanged(&tree);
        ++work->idle_frames;
        return;
    }
    Focal_LayerGL_build(&batch, &tree, WIDTH, HEIGHT, 0, 0);
    ++work->builds;
    work->quads += batch.quads;
    for (unsigned int i = 0; i < count; ++i)
        work->damage_pixels += (unsigned int)((damage[i].right - damage[i].left) *
                                              (damage[i].bottom - damage[i].top));
    Focal_LayerTree_drawn(&tree, WIDTH, HEIGHT);
}

/* Refreshes until nothing moves and no motion waits for its time. A refresh
 * steps a frame while the toolkit has one pending or a waiting motion is
 * due, as FM_FocalHost_outputBoundary decides it. */
static struct work run(void)
{
    struct work work = {0};
    const uint32_t passes = Focal_layoutPasses(ui);
    const struct Focal_FrameWork fw_before = Focal_frameWork;
    uint32_t at = 0;
    int stepped = 1, host = 0;
    while (work.refreshes < 600 &&
           (stepped || Focal_pending(ui) || Focal_motionTime(ui, &at) ||
            (host & FOCAL_HOST_WAITING))) {
        int frame;
        ++work.refreshes;
        now += REFRESH_MS;
        stepped = 0;
        /* The UI steps only for work it has; the draw moves what flies. */
        frame = work.refreshes == 1 || Focal_pending(ui) ||
            (Focal_motionTime(ui, &at) && (int32_t)(now - at) >= 0);
        if (!frame && !(host & FOCAL_HOST_MORE) &&
            !((host & FOCAL_HOST_WAITING) && now >= Focal_animationHostWakeMs)) continue;
        if (frame) {
            stepped = Focal_frame(ui, page, 0, revision, now);
            ++work.frames;
            if (Focal_Presentation_waiting(ui)) {
                const struct Focal_FramePass *pass = Focal_captureFrame(ui);
                Focal_frameDrawn(ui, pass->sequence);
                Focal_framePresented(ui, now);
                (void)Focal_captureFrame(ui);
            }
        }
        host = Focal_animationHostDraw(ui, &tree, now);
        if (host & (FOCAL_HOST_DREW | FOCAL_HOST_MORE)) stepped = 1;
        if (frame || (host & FOCAL_HOST_DREW)) draw(&work);
    }
    work.layout_passes = Focal_layoutPasses(ui) - passes;
    work.table_slots = Focal_frameWork.table_slots - fw_before.table_slots;
    work.map_steps = Focal_frameWork.map_steps - fw_before.map_steps;
    return work;
}

static struct work key(uint8_t direction)
{
    struct Focal_Event event = {.kind = FOCAL_MOVE, .direction = direction, .time_ms = now};
    (void)Focal_dispatch(ui, &event);
    return run();
}

static struct work dial(int amount)
{
    struct Focal_Event event = {.kind = FOCAL_ADJUST, .amount = amount,
                                .dial = FOCAL_DIAL_FRONT, .time_ms = now};
    (void)Focal_dispatch(ui, &event);
    return run();
}

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    list_focus = (struct Focal_FocusRequest){0};
    revision = 1;
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    const uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, WIDTH, HEIGHT);
    ui = Focal_create(calloc(1, Focal_storageSize()), Focal_storageSize());
    if (!ui || Focal_init(ui, &tree, owners, malloc(Focal_LayerLayout_memorySize(ELEMENTS)),
                          ELEMENTS, roots, &hooks)) return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    Focal_LayerGL_init(&batch);
    (void)run();
    return !Focal_error(ui);
}

static void report(const char *scene, const struct work *work)
{
    printf("frame work: %-22s refreshes %3u  frames %3u  layout %3u  builds %3u"
           "  idle frames %3u  slots %6u  maps %6u  quads %6u  damage %8u px\n", scene,
           work->refreshes, work->frames, work->layout_passes, work->builds, work->idle_frames,
           work->table_slots, work->map_steps, work->quads, work->damage_pixels);
}

/* A ceiling is the count measured when it was last lowered. Lower one when a
 * change lowers its count; never raise one to make a change pass. The scroll's
 * ceilings sit 5% over its counts (701 quads, 2,804,485 pixels, 14 frames in
 * the 200 ms glide on 2026-12-26; far scrolls 726 quads and 15 frames), since
 * the last frame of a motion can differ by one between host compilers. */
enum {
    MOVE_FRAMES = 1, MOVE_QUADS = 21, MOVE_DAMAGE = 103680,
    SCROLL_FRAMES = 15, SCROLL_LAYOUT_PASSES = 1,
    SCROLL_QUADS = 737, SCROLL_DAMAGE = 2944710,
    FAR_FRAMES = 16, FAR_QUADS = 763,
};
#define CEILING(work, field, ceiling) \
    EXPECT_TRUE_MSG((work).field <= (ceiling), #field " rose above its ceiling")

/* How far the list has scrolled, or -1 before it is placed. */
static void read_offset(void *context)
{
    struct Focal_ScrollMetrics metrics;
    *(float *)context = Focal_ScrollView_metrics(CLAY_ID("scroll").id, &metrics) ?
        metrics.offset : -1.0f;
}

/* The list's focused row, or ROWS when the list is absent. */
static void read_focused(void *context)
{
    *(uint32_t *)context = Focal_LazyList_focused(CLAY_ID("rows").id, ROWS);
}

static uint32_t focused_row(void)
{
    uint32_t row = ROWS;
    Focal_step(ui, read_focused, &row);
    return row;
}

static float scroll_offset(void)
{
    float offset = -1.0f;
    Focal_step(ui, read_offset, &offset);
    return offset;
}

UTEST(frame_work, a_highlight_move_and_a_one_row_scroll)
{
    /* The rows the page shows whole: the last DOWN among them scrolls. */
    const unsigned int visible = (unsigned int)((HEIGHT - TITLE) / ROW);
    ASSERT_TRUE(setup());
    ASSERT_EQ(0u, focused_row());
    /* DOWN within the page: the highlight moves, nothing scrolls. */
    const struct work move = key(FOCAL_DOWN);
    report("highlight move", &move);
    const uint32_t move_row = focused_row();
    const float move_offset = scroll_offset();
    /* DOWN to the last row on screen, then one more: the list scrolls a row. */
    for (unsigned int i = 2; i < visible; ++i) (void)key(FOCAL_DOWN);
    const uint32_t page_row = focused_row();
    const float page_offset = scroll_offset();
    const struct work scroll = key(FOCAL_DOWN);
    report("one-row scroll", &scroll);
    ASSERT_TRUE(!Focal_error(ui));
    /* The scenes happened, so the ceilings below measure them: each DOWN
     * focused the next row, the list stayed where it was until the last
     * one, which scrolled it exactly one row, and each scene repainted
     * something (the move the two rows the highlight left and reached, the
     * scroll the list at least once). */
    EXPECT_EQ(1u, move_row);
    EXPECT_EQ(visible - 1u, page_row);
    EXPECT_EQ(visible, focused_row());
    EXPECT_EQ(0.0f, move_offset);
    EXPECT_EQ(0.0f, page_offset);
    EXPECT_EQ(ROW, scroll_offset());
    EXPECT_GE(move.builds, 1u);
    EXPECT_GE(move.damage_pixels, (unsigned int)(2.0f * WIDTH * ROW));
    EXPECT_GE(scroll.builds, 1u);
    EXPECT_GE(scroll.damage_pixels, (unsigned int)(WIDTH * (HEIGHT - TITLE)));
    ASSERT_TRUE(scroll.frames > move.frames);
    CEILING(move, frames, MOVE_FRAMES);
    CEILING(move, quads, MOVE_QUADS);
    CEILING(move, damage_pixels, MOVE_DAMAGE);
    CEILING(scroll, frames, SCROLL_FRAMES);
    CEILING(scroll, layout_passes, SCROLL_LAYOUT_PASSES);
    CEILING(scroll, quads, SCROLL_QUADS);
    CEILING(scroll, damage_pixels, SCROLL_DAMAGE);
}

static struct work request_section(uint32_t first, uint32_t end)
{
    list_focus = (struct Focal_FocusRequest){
        .index = first, .serial = list_focus.serial + 1u,
        .reveal_first = first, .reveal_end = end,
    };
    ++revision;
    return run();
}

struct focus_query { uint32_t id; uint32_t focused; };
static void query_focused_fn(void *ctx)
{
    struct focus_query *q = ctx;
    q->focused = Focal_LazyList_focused(q->id, FOCAL_LAZY_NO_FOCUS);
}
static uint32_t query_focused(uint32_t id)
{
    struct focus_query q = {.id = id, .focused = FOCAL_LAZY_NO_FOCUS};
    Focal_step(ui, query_focused_fn, &q);
    return q.focused;
}

/* A tab's section and a front-dial page scroll there in the time a one-row
 * scroll takes, however far they are. */
UTEST(frame_work, a_section_and_a_page_scroll)
{
    ASSERT_TRUE(setup());
    const struct work section = request_section(20, 32);
    report("section", &section);
    EXPECT_EQ(20u, query_focused(CLAY_ID("rows").id));
    CEILING(section, frames, FAR_FRAMES);
    CEILING(section, quads, FAR_QUADS);
    const struct work turn = dial(-8);
    report("dial -8", &turn);
    EXPECT_EQ(12u, query_focused(CLAY_ID("rows").id));
    CEILING(turn, frames, FAR_FRAMES);
    CEILING(turn, quads, FAR_QUADS);
    EXPECT_TRUE(!Focal_error(ui));
}

UTEST_MAIN()

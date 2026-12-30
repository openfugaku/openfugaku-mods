/* How every list moves, as the camera draws it at its 18 ms refresh: a menu
 * of whole pages, the same menu scrolling row by row, and a picker wheel
 * under a fixed bar. The highlight is on its new row in the first frame after
 * a step and never travels there; the rows glide, turn without a jump, never
 * lose the focused row, and leave nothing to draw once the list settles. */
#include "focal_lazy_list.h"
#include "focal_scroll_view.h"
#include "focal_ui.h"
#include "animation_host.h"
#include "x70_glyphs.h"
#include "utest.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 640
#define ROW 60.0f
#define VIEWPORT 320.0f /* five rows and a third of the next */
#define PAGE 5u
#define ROWS 18u
#define REFRESH_MS 18u
#define GLIDE_FRAMES 13u /* 200 ms, and the frame that ends it */
#define LAYERS 160
#define ITEMS 4096
#define TEXT_BYTES 1024
#define ELEMENTS 512

enum list_kind { PAGES, ROWS_SCROLL, WHEEL };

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
static void *storage, *clay_memory;
static uint32_t now;
static enum list_kind kind;
static unsigned int focus_calls;
static struct Focal_FocusRequest request;
static uint32_t revision;

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

static float row_height(const void *context, uint32_t index)
{
    (void)context;
    (void)index;
    return ROW;
}

static uint32_t list_id(void) { return CLAY_ID("rows").id; }
static uint32_t cell_id(uint32_t index) { return Focal_LazyList_cellID(list_id(), index); }

static void row(const void *props)
{
    const struct Focal_LazyRow *cell = props;
    CLAY(CLAY_ID("row"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        if (kind != WHEEL)
            FOCAL_LAYER(((Clay_ElementId){.id = Focal_LazyList_highlightID(cell_id(cell->index))}),
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                .backgroundColor = {200, 30, 30, 255}) {}
        CLAY(CLAY_ID("mark"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
            .backgroundColor = {255, 255, 255, 255}}) {}
    }
}

static void row_focus(const void *context, uint32_t cell, enum Focal_LazyRowFocus focus)
{
    const uint16_t layer = Focal_Layer_index(Focal_LazyList_highlightID(cell));
    (void)context;
    if (layer != FOCAL_LAYER_NONE)
        Focal_setLayerOpacity(layer, focus == FOCAL_LAZY_ROW_UNSELECTED ? 0.0f : 1.0f);
}

static void bar(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("bar"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                          .backgroundColor = {200, 30, 30, 96}}) {}
}

static void on_focus(void *context, uint32_t index)
{
    (void)context;
    (void)index;
    ++focus_calls;
}

static void page(const void *props)
{
    static const struct Focal_ScrollViewStyle style = {0};
    const float pad = kind == WHEEL ? (VIEWPORT - ROW) / 2.0f : 0.0f;
    (void)props;
    FOCAL_SCROLL_VIEW(CLAY_ID("scroll"), &style,
                      .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
        CLAY(CLAY_ID("above"), {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                      CLAY_SIZING_FIXED(pad)}}}) {}
        (void)Focal_LazyList(CLAY_ID("rows"), &(struct Focal_LazyListProps){
            .count = ROWS, .row_length = row_height, .row = row, .on_focus = on_focus,
            .row_focus = kind == WHEEL ? 0 : row_focus,
            .focus_decoration = kind == WHEEL ? bar : 0,
            .centered_focus = kind == WHEEL, .paging = kind == PAGES ? &Focal_listPaging : 0,
            .focus = request, .wraps = 1});
        CLAY(CLAY_ID("below"), {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                      CLAY_SIZING_FIXED(pad)}}}) {}
    }
}

/* One refresh: the UI steps when it has work or `pass`, then the draw moves
 * what flies. Returns whether another refresh has anything to do. */
static int refresh(int pass)
{
    now += REFRESH_MS;
    if (pass || Focal_pending(ui)) (void)Focal_frame(ui, page, 0, revision, now);
    return (Focal_animationHostDraw(ui, &tree, now) & (FOCAL_HOST_DREW | FOCAL_HOST_MORE)) ||
        Focal_pending(ui);
}

static unsigned int settle(void)
{
    unsigned int frames = 1;
    while (refresh(frames == 1) && frames < 600) ++frames;
    return frames;
}

static int setup(enum list_kind list, int reduced)
{
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, 0, 0, 0, 0};
    if (ui) Focal_reset(ui);
    kind = list;
    now = 1000;
    request = (struct Focal_FocusRequest){0};
    revision = 1;
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    const uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, WIDTH, VIEWPORT);
    if (!storage) storage = calloc(1, Focal_storageSize());
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    ui = Focal_create(storage, Focal_storageSize());
    if (!ui || Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks)) return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    Focal_setReducedMotion(ui, reduced);
    (void)settle();
    focus_calls = 0;
    return !Focal_error(ui);
}

static void press(int rows)
{
    struct Focal_Event event = {.kind = FOCAL_ADJUST, .amount = (int16_t)rows, .time_ms = now};
    if (rows == 1 || rows == -1)
        event = (struct Focal_Event){.kind = FOCAL_MOVE, .time_ms = now,
                                     .direction = rows > 0 ? FOCAL_DOWN : FOCAL_UP};
    (void)Focal_dispatch(ui, &event);
}

static void read_focused(void *out) { *(uint32_t *)out = Focal_LazyList_focused(list_id(), ROWS); }

static uint32_t focused(void)
{
    uint32_t index = ROWS;
    Focal_step(ui, read_focused, &index);
    return index;
}

static float scroll_offset(void)
{
    const uint16_t content = Focal_Layer_find(&tree, Focal_childID(CLAY_ID("scroll").id, 1));
    return tree.layers[content].model.bounds_origin_y;
}

static float screen_y(uint16_t layer)
{
    struct Focal_LayerMap map;
    Focal_Layer_frameMap(&tree, layer, &map);
    return map.y;
}

/* Where the highlight is on screen: whole, on the focused row alone and at
 * that row's place; NAN, which passes no comparison, otherwise. */
static float highlight_y(void)
{
    float at = NAN;
    for (uint32_t index = 0; index < ROWS; ++index) {
        const uint16_t cell = Focal_Layer_find(&tree, cell_id(index));
        const uint16_t layer = Focal_Layer_find(&tree, Focal_LazyList_highlightID(cell_id(index)));
        if (cell == FOCAL_LAYER_NONE || layer == FOCAL_LAYER_NONE ||
            tree.layers[layer].model.opacity == 0.0f) continue;
        if (index != focused() || tree.layers[layer].model.position_y != 0.0f ||
            (tree.layers[cell].model.flags & FOCAL_LAYER_MASKS_TO_BOUNDS)) return NAN;
        at = screen_y(layer);
    }
    return at;
}

/* The settled list: its row highlighted, whole and alone, no clip left, and
 * later refreshes with nothing to do. */
static void expect_settled(int *utest_result)
{
    unsigned int lit = 0;
    if (kind != WHEEL) {
        for (uint32_t index = 0; index < ROWS; ++index) {
            const uint16_t cell = Focal_Layer_find(&tree, cell_id(index));
            const uint16_t layer = Focal_Layer_find(&tree, Focal_LazyList_highlightID(cell_id(index)));
            if (cell == FOCAL_LAYER_NONE) continue;
            EXPECT_FALSE(tree.layers[cell].model.flags & FOCAL_LAYER_MASKS_TO_BOUNDS);
            EXPECT_EQ(0.0f, tree.layers[layer].model.position_y);
            if (tree.layers[layer].model.opacity == 0.0f) continue;
            EXPECT_EQ(focused(), index);
            ++lit;
        }
        EXPECT_EQ(1u, lit);
    }
    EXPECT_FALSE(Focal_pending(ui));
    for (int i = 0; i < 20; ++i) EXPECT_FALSE_MSG(refresh(0), i ? "a later refresh" : "the first refresh");
    EXPECT_FALSE(Focal_error(ui));
}

/* On its row in the first frame, and nothing left to draw after it. */
UTEST(list_glide, the_highlight_moves_at_once)
{
    static const enum list_kind lists[] = {PAGES, ROWS_SCROLL};
    for (unsigned int l = 0; l < sizeof lists / sizeof lists[0]; ++l) {
        ASSERT_TRUE(setup(lists[l], 0));
        for (uint32_t i = 1; i < PAGE; ++i) {
            press(1);
            EXPECT_EQ(i, focused());
            (void)refresh(0);
            EXPECT_NEAR(i * ROW, highlight_y(), 0.01f);
            EXPECT_EQ(0.0f, scroll_offset());
            EXPECT_FALSE(refresh(0));
        }
        expect_settled(utest_result);
    }
}

UTEST(list_glide, a_page_glides_in_and_shows_no_cut_row_at_rest)
{
    ASSERT_TRUE(setup(PAGES, 0));
    press((int)PAGE - 1);
    (void)settle();
    /* The next page was built while the list was at rest. */
    EXPECT_NE(FOCAL_LAYER_NONE, Focal_Layer_find(&tree, cell_id(2u * PAGE - 1u)));
    EXPECT_EQ(0.0f, tree.layers[Focal_Layer_find(&tree, cell_id(PAGE))].model.opacity);
    const uint32_t passes = Focal_layoutPasses(ui);
    press(1);
    float last = 0.0f;
    unsigned int frames = 0;
    while (refresh(0)) {
        const float at = scroll_offset();
        EXPECT_TRUE(at > last || at == PAGE * ROW);
        /* The bar is on its row and rides in with the page. */
        EXPECT_NEAR(PAGE * ROW - at, highlight_y(), 0.51f);
        if (!frames) EXPECT_EQ(passes, Focal_layoutPasses(ui));
        last = at;
        ASSERT_TRUE(++frames < 60u);
    }
    EXPECT_EQ(PAGE * ROW, last);
    EXPECT_EQ(PAGE, focused());
    EXPECT_EQ(1.0f, tree.layers[Focal_Layer_find(&tree, cell_id(PAGE))].model.opacity);
    (void)settle();
    expect_settled(utest_result);

    /* Back up: the page below fades out as the first one arrives. */
    press(-1);
    (void)refresh(0);
    EXPECT_TRUE(scroll_offset() < PAGE * ROW && scroll_offset() > 0.0f);
    (void)settle();
    EXPECT_EQ(0.0f, scroll_offset());
    EXPECT_EQ(0.0f, tree.layers[Focal_Layer_find(&tree, cell_id(PAGE))].model.opacity);
    expect_settled(utest_result);
}

UTEST(list_glide, a_press_turns_a_glide_from_where_it_is)
{
    ASSERT_TRUE(setup(WHEEL, 0));
    press(1);
    for (int i = 0; i < 3; ++i) (void)refresh(0);
    const float forward = scroll_offset();
    EXPECT_TRUE(forward > 0.0f && forward < ROW);
    press(-1);
    (void)refresh(0);
    EXPECT_TRUE(scroll_offset() < forward && scroll_offset() > 0.0f);
    (void)settle();
    EXPECT_EQ(0.0f, scroll_offset());
    expect_settled(utest_result);
}

/* A held key and a fast dial: a press every other refresh, none waiting for
 * a glide. Every press moves focus at once, and the list settles one glide
 * after the last. */
UTEST(list_glide, no_press_waits_or_is_lost)
{
    static const enum list_kind lists[] = {PAGES, ROWS_SCROLL, WHEEL};
    for (unsigned int l = 0; l < sizeof lists / sizeof lists[0]; ++l) {
        ASSERT_TRUE(setup(lists[l], 0));
        for (uint32_t i = 1; i <= 12u; ++i) {
            press(1);
            EXPECT_EQ(i, focused());
            EXPECT_EQ(i, focus_calls);
            (void)refresh(0);
            (void)refresh(0);
        }
        EXPECT_LE(settle(), GLIDE_FRAMES + ROWS); /* and rows built ahead */
        EXPECT_EQ(12u, focused());
        expect_settled(utest_result);
        press(-7);
        press(3);
        EXPECT_EQ(8u, focused());
        (void)settle();
        expect_settled(utest_result);
    }
}

UTEST(list_glide, the_wheel_moves_under_a_fixed_bar)
{
    ASSERT_TRUE(setup(WHEEL, 0));
    const uint16_t fixed = Focal_Layer_find(&tree, Focal_LazyList_decorationID(list_id()));
    ASSERT_NE(FOCAL_LAYER_NONE, fixed);
    const float at = screen_y(fixed);
    EXPECT_EQ((VIEWPORT - ROW) / 2.0f, at);
    press(2);
    EXPECT_EQ(2u, focused());
    float last = 0.0f;
    unsigned int frames = 0;
    while (refresh(0)) {
        EXPECT_TRUE(scroll_offset() > last || scroll_offset() == 2.0f * ROW);
        last = scroll_offset();
        /* To the pixel the batch rounds to. */
        EXPECT_NEAR(at, screen_y(fixed), 0.5f);
        ASSERT_TRUE(++frames < 60u);
    }
    EXPECT_LE(frames, GLIDE_FRAMES + ROWS);
    EXPECT_EQ(2.0f * ROW, last);
    EXPECT_EQ(at, screen_y(fixed));
    EXPECT_EQ(1u, focus_calls);
    expect_settled(utest_result);
}

/* The rows glide to `press`'s or the request's row: they are on their way in
 * the first frame, within a viewport of it, always toward it, with a row
 * under every part of the viewport. */
static void expect_scrolls(int *utest_result, uint32_t row, float from, int direction)
{
    float last = NAN;
    unsigned int frames = 0;
    while (refresh(!frames)) {
        const float at = scroll_offset();
        EXPECT_EQ(row, focused());
        if (!frames) EXPECT_NE(from, at);
        else EXPECT_TRUE(direction > 0 ? at >= last : at <= last);
        for (uint32_t index = 0; index < ROWS && kind != WHEEL; ++index)
            if ((index + 1u) * ROW > at + 0.5f && index * ROW < at + VIEWPORT - 0.5f &&
                (kind != PAGES || index / PAGE == row / PAGE))
                EXPECT_NE(FOCAL_LAYER_NONE, Focal_Layer_find(&tree, cell_id(index)));
        if (kind != WHEEL) EXPECT_FALSE(isnan(highlight_y()));
        last = at;
        ASSERT_TRUE(++frames < 60u);
    }
    EXPECT_GE(frames, GLIDE_FRAMES - 3u);
    expect_settled(utest_result);
}

/* However far the row is: a wrap, a fast dial and a request (a tab's
 * section) all scroll there. */
UTEST(list_glide, every_way_to_a_far_row_scrolls)
{
    static const enum list_kind lists[] = {PAGES, ROWS_SCROLL, WHEEL};
    for (unsigned int l = 0; l < sizeof lists / sizeof lists[0]; ++l) {
        ASSERT_TRUE(setup(lists[l], 0));
        press(-1);
        expect_scrolls(utest_result, ROWS - 1u, 0.0f, 1);
        float from = scroll_offset();
        press(1);
        expect_scrolls(utest_result, 0, from, -1);
        press(12);
        expect_scrolls(utest_result, 12, 0.0f, 1);
        from = scroll_offset();
        request = (struct Focal_FocusRequest){
            .index = 1, .serial = 1, .reveal_first = 1, .reveal_end = 2};
        ++revision;
        expect_scrolls(utest_result, 1, from, -1);
    }
}

/* MENU ANIMATIONS OFF. */
UTEST(list_glide, reduced_motion_moves_at_once)
{
    static const enum list_kind lists[] = {PAGES, ROWS_SCROLL, WHEEL};
    for (unsigned int l = 0; l < sizeof lists / sizeof lists[0]; ++l) {
        ASSERT_TRUE(setup(lists[l], 1));
        for (uint32_t i = 1; i <= PAGE; ++i) {
            press(1);
            const float landed = scroll_offset();
            (void)refresh(0);
            EXPECT_EQ(landed, scroll_offset());
            if (kind != WHEEL)
                EXPECT_TRUE(fabsf(highlight_y() - (i * ROW - landed)) < 0.01f);
            (void)settle();
            EXPECT_EQ(landed, scroll_offset());
        }
        EXPECT_EQ(PAGE, focused());
        expect_settled(utest_result);
    }
}

UTEST_MAIN()

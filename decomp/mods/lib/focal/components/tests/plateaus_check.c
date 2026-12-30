/* A caret between its fades and a spinner between its steps change nothing,
 * so they ask for no frame: their motion waits for the time of the next
 * change (Focal_startMotionAt). A caret's fade is a record the draw steps. */
#include "Caret.h"
#include "Spinner.h"
#include "focal_ui.h"
#include "../../ui/tests/animation_host.h"
#include "utest.h"
#include <stdlib.h>

static struct Focal_DLItem items[256];
static char text[64];
static struct Focal_Layer layers[16];
static struct Focal_DLSpan *compact[16];
static struct Focal_LayerMemo roots[16];
static struct Focal_Owner owners[16];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_UI *ui;
static void *clay;

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

static int show_spinner;
static void screen(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("screen"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        if (show_spinner) FOCAL_SPINNER("busy");
        else FOCAL_CARET("caret", .color = {255, 255, 255, 255}, .width = 2, .height = 20);
    }
}

static int frame(double now) { return Focal_frame(ui, screen, 0, 1, now); }
static int draw(double now) { return Focal_animationHostDraw(ui, &tree, now); }

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    Focal_DLArena_init(&arena, items, 256, text, 64);
    Focal_LayerTree_init(&tree, layers, 16, &arena, compact);
    const uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, 100, 100);
    clay = malloc(Focal_LayerLayout_memorySize(64));
    ui = Focal_create(calloc(1, Focal_storageSize()), Focal_storageSize());
    if (!ui || Focal_init(ui, &tree, owners, clay, 64, roots, &hooks)) return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    return 1;
}

/* The one layer that is neither the root nor the screen's own. */
static const struct Focal_Layer *owned_layer(void)
{
    for (uint16_t i = 1; i < tree.count; ++i)
        if (tree.layers[i].model.id && owners[i].move) return &tree.layers[i];
    return 0;
}

UTEST(plateaus, caret_waits_for_each_fade)
{
    uint32_t at = 0;
    show_spinner = 0;
    ASSERT_TRUE(setup());
    /* Laid out at 1000: on until 1520, fading to 1650, off until 1870,
     * fading in to 2000. */
    frame(1000);
    ASSERT_TRUE(!Focal_error(ui));
    const struct Focal_Layer *caret = owned_layer();
    ASSERT_TRUE(caret != 0);
    frame(1016);
    ASSERT_TRUE(caret->model.opacity == 1.0f);
    ASSERT_TRUE(!Focal_pending(ui) && Focal_motionTime(ui, &at) && at == 1520);
    ASSERT_TRUE(!frame(1300) && caret->model.opacity == 1.0f);
    /* A fade is one record the draw steps: the owner runs at its start and
     * end, and no UI step runs between them. */
    frame(1520);
    ASSERT_TRUE(!Focal_pending(ui) && Focal_motionTime(ui, &at) && at == 1650);
    ASSERT_TRUE(draw(1520) & FOCAL_HOST_MORE);
    ASSERT_TRUE(caret->model.opacity == 1.0f);
    draw(1585);
    ASSERT_TRUE(caret->model.opacity > 0.4f && caret->model.opacity < 0.6f);
    ASSERT_TRUE(!Focal_pending(ui));
    draw(1650);
    frame(1650);
    ASSERT_TRUE(caret->model.opacity == 0.0f);
    ASSERT_TRUE(!Focal_pending(ui) && Focal_motionTime(ui, &at) && at == 1870);
    ASSERT_TRUE(!(draw(1660) & FOCAL_HOST_MORE));
    ASSERT_TRUE(!frame(1800) && caret->model.opacity == 0.0f);
    frame(1870);
    draw(1935);
    ASSERT_TRUE(caret->model.opacity > 0.4f && caret->model.opacity < 0.6f);
    draw(2000);
    frame(2000);
    ASSERT_TRUE(caret->model.opacity == 1.0f);
    ASSERT_TRUE(!Focal_pending(ui) && Focal_motionTime(ui, &at) && at == 2520);
    /* A late frame still shows the cycle's value for its own time. */
    frame(2700);
    draw(2700);
    ASSERT_TRUE(caret->model.opacity == 0.0f && Focal_motionTime(ui, &at) && at == 2870);
    free(clay);
}

UTEST(plateaus, spinner_waits_for_each_step)
{
    uint32_t at = 0;
    show_spinner = 1;
    ASSERT_TRUE(setup());
    frame(5000);
    ASSERT_TRUE(!Focal_error(ui));
    frame(5016);
    ASSERT_TRUE(!Focal_pending(ui) && Focal_motionTime(ui, &at) && at == 5250);
    ASSERT_TRUE(!frame(5200));
    /* A step lays out the spinner's content, then waits for the next. */
    const uint32_t passes = Focal_layoutPasses(ui);
    ASSERT_TRUE(frame(5250));
    frame(5266);
    ASSERT_TRUE(Focal_layoutPasses(ui) > passes);
    ASSERT_TRUE(!Focal_pending(ui) && Focal_motionTime(ui, &at) && at == 5500);
    free(clay);
}

UTEST_MAIN()

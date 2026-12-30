/* The animation tables' storage in the toolkit (focal_ui.h, "Animations"):
 * allocated by the first flight, grown by the flights that need more, and
 * released once nothing holds a record. */
#include "animation_host.h"
#include "utest.h"

#include <stdlib.h>

#define LAYERS 8u
#define ELEMENTS 32u
#define BLOCKS 3 /* the animations, and a block for each table */
#define FLIGHTS 40u /* past two growths of the records and of the bindings */

static struct Focal_DLItem items[64];
static char text[64];
static struct Focal_Layer layers[LAYERS];
static struct Focal_DLSpan *compact[LAYERS];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_LayerMemo roots[LAYERS];
static struct Focal_Owner owners[LAYERS];
static struct Focal_UI *ui;
static void *ui_storage, *clay_memory;

static int blocks, refuse;
static void *test_allocate(unsigned int bytes)
{
    if (refuse) return 0;
    ++blocks;
    return malloc(bytes);
}
static void test_release(void *block)
{
    --blocks;
    free(block);
}

static unsigned int moves;
static int moved(void *state, uint16_t layer, double now_ms)
{
    (void)state;
    (void)layer;
    (void)now_ms;
    ++moves;
    return 0;
}

static uint32_t box_id(unsigned int index) { return CLAY_IDI("box", index).id; }

static void page(const void *props)
{
    const Clay_LayoutConfig box = {.sizing = {CLAY_SIZING_FIXED(40), CLAY_SIZING_FIXED(40)}};
    (void)props;
    Focal_own(box_id(0), 0, moved, 0, &moves);
    FOCAL_LAYER(CLAY_IDI("box", 0), .layout = box) {}
    FOCAL_LAYER(CLAY_IDI("box", 1), .layout = box) {}
}

static int start(void)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    Focal_DLArena_init(&arena, items, 64, text, sizeof text);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    Focal_Layer_setFrame(&tree, Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0), 0, 0, 200, 200);
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    ui = Focal_create(ui_storage, Focal_storageSize());
    if (!ui || Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks)) return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    refuse = 0;
    (void)Focal_frame(ui, page, 0, 1, 0.0);
    blocks = 0;
    moves = 0;
    return !Focal_error(ui);
}

/* Flight `channel` moves box 1 to `channel` over 100 ms: x for even
 * channels, y for odd ones. */
static int fly(unsigned int channel)
{
    const struct Focal_Flight flight = {
        .curve = Focal_Curve_timed(100.0f, FOCAL_EASE_LINEAR), .target = (float)channel,
        .flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_AT_PRESENTATION};
    const uint16_t layer = Focal_Layer_index(box_id(0));
    if (Focal_animate(layer, channel, &flight)) return 0;
    return !Focal_animationBind(layer, channel, box_id(1),
                                channel % 2u ? FOCAL_ANIMATE_POSITION_Y : FOCAL_ANIMATE_POSITION_X,
                                0.0f, 1.0f, 1.0f, 0.0f);
}

static unsigned int flown;
static void fly_all(void *context)
{
    for (unsigned int i = 0; i < *(unsigned int *)context; ++i) flown += (unsigned int)fly(i);
}

static void fly_one(void *context) { flown += (unsigned int)fly(*(const unsigned int *)context); }

static struct Focal_AnimationValue read_value;
static int read_ok;
static void read_channel(void *context)
{
    read_ok = Focal_animationValue(Focal_Layer_index(box_id(0)), *(unsigned int *)context,
                                   &read_value);
}

static void remove_all(void *context)
{
    for (unsigned int i = 0; i < *(unsigned int *)context; ++i)
        Focal_animationRemove(Focal_Layer_index(box_id(0)), i);
}

UTEST(animation, storage_grows_for_the_flights_and_goes_with_them)
{
    unsigned int count = 1, channel;
    ASSERT_TRUE(start());
    flown = 0;
    Focal_step(ui, fly_all, &count);
    ASSERT_EQ(flown, 1u);
    EXPECT_EQ(blocks, BLOCKS);
    (void)Focal_animationHostDraw(ui, &tree, 20.0);

    /* More, asked for with the first one under way. */
    count = FLIGHTS;
    flown = 0;
    Focal_step(ui, fly_all, &count);
    ASSERT_EQ(flown, FLIGHTS);
    /* The draw keeps its block until the commit takes the larger one. */
    EXPECT_EQ(blocks, BLOCKS + 1);
    (void)Focal_animationHostDraw(ui, &tree, 40.0);
    EXPECT_EQ(blocks, BLOCKS);
    for (double now = 40.0; now < 260.0; now += 20.0)
        (void)Focal_animationHostDraw(ui, &tree, now);
    for (channel = 0; channel < FLIGHTS; ++channel) {
        Focal_step(ui, read_channel, &channel);
        ASSERT_TRUE(read_ok);
        EXPECT_EQ(read_value.phase, FOCAL_ANIMATION_REST);
        EXPECT_EQ(read_value.value, (float)channel);
    }
    /* The last binding of each property wrote its end. */
    {
        const struct Focal_LayerModel *box =
            &tree.layers[Focal_Layer_find(&tree, box_id(1))].model;
        EXPECT_EQ(box->position_x, (float)(FLIGHTS - 2u));
        EXPECT_EQ(box->position_y, (float)(FLIGHTS - 1u));
    }
    /* All of them ended at once: the owner ran once. */
    (void)Focal_frame(ui, page, 0, 1, 260.0);
    EXPECT_EQ(moves, 1u);

    Focal_step(ui, remove_all, &count);
    (void)Focal_animationHostDraw(ui, &tree, 280.0);
    EXPECT_EQ(blocks, 0);
    EXPECT_FALSE(Focal_error(ui));
}

/* A draw may step between a request that grows the tables and its commit, as
 * it can while a root's key runs: what flies moves on, and ends once. */
UTEST(animation, a_draw_between_a_growth_and_its_commit_loses_nothing)
{
    unsigned int count = 1, channel = 0;
    const uint16_t box = 2;
    ASSERT_TRUE(start());
    flown = 0;
    channel = 80u;
    Focal_step(ui, fly_one, &channel);
    ASSERT_EQ(flown, 1u);
    (void)Focal_animationHostDraw(ui, &tree, 0.0);
    count = 20u;
    Focal_step(ui, fly_all, &count);
    (void)Focal_animationStep(ui, 50.0, Focal_animationApplyLayer, &tree);
    EXPECT_EQ(tree.layers[box].model.position_x, 40.0f);
    /* It ends in a draw the larger table has yet to replace. */
    (void)Focal_animationStep(ui, 120.0, Focal_animationApplyLayer, &tree);
    EXPECT_EQ(tree.layers[box].model.position_x, 80.0f);
    (void)Focal_animationHostDraw(ui, &tree, 140.0);
    Focal_step(ui, read_channel, &channel);
    ASSERT_TRUE(read_ok);
    EXPECT_EQ(read_value.phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(read_value.value, 80.0f);
    (void)Focal_frame(ui, page, 0, 1, 140.0);
    EXPECT_EQ(moves, 1u);
}

/* A touch reaches a layer where the last drawn frame shows it, not where its
 * flight started or ends. */
UTEST(animation, a_touch_lands_on_a_layer_where_it_is_shown)
{
    const unsigned int far = 100u; /* box 1, laid out at x 40, to x 140 */
    float x, y;
    uint16_t box;
    ASSERT_TRUE(start());
    flown = 0;
    Focal_step(ui, fly_one, (void *)&far);
    ASSERT_EQ(flown, 1u);
    box = Focal_Layer_find(&tree, box_id(1));
    tree.layers[box].model.flags |= FOCAL_LAYER_INTERACTIVE;
    (void)Focal_animationHostDraw(ui, &tree, 0.0);
    (void)Focal_animationHostDraw(ui, &tree, 50.0);
    ASSERT_EQ(tree.layers[box].model.position_x, 50.0f);
    EXPECT_EQ(Focal_Layer_hitTest(&tree, 125.0f, 20.0f, &x, &y), box);
    EXPECT_EQ(x, 35.0f);
    EXPECT_NE(Focal_Layer_hitTest(&tree, 85.0f, 20.0f, &x, &y), box);
    EXPECT_NE(Focal_Layer_hitTest(&tree, 135.0f, 20.0f, &x, &y), box);
    (void)Focal_animationHostDraw(ui, &tree, 120.0);
    EXPECT_EQ(Focal_Layer_hitTest(&tree, 175.0f, 20.0f, &x, &y), box);
}

/* Without memory to grow, what flies goes on and the rest stay where their
 * owners put them. */
UTEST(animation, a_refused_growth_leaves_what_flies)
{
    unsigned int count = 1;
    ASSERT_TRUE(start());
    flown = 0;
    Focal_step(ui, fly_all, &count);
    refuse = 1;
    count = FLIGHTS;
    Focal_step(ui, fly_all, &count);
    EXPECT_GT(flown, 1u);
    EXPECT_LT(flown, FLIGHTS);
    EXPECT_FALSE(Focal_error(ui));
    for (double now = 20.0; now < 260.0; now += 20.0)
        (void)Focal_animationHostDraw(ui, &tree, now);
    count = 2;
    Focal_step(ui, read_channel, &count);
    ASSERT_TRUE(read_ok);
    EXPECT_EQ(read_value.value, 2.0f);
    EXPECT_EQ(blocks, BLOCKS);
    Focal_animationRelease(ui);
    EXPECT_EQ(blocks, 0);
}

UTEST_MAIN()

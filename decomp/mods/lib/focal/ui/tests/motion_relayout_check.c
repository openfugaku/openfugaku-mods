/* Motion sets layer properties only: in debug builds a motion callback that
 * asks for layout and keeps moving is a toolkit error. Release builds keep
 * running it. Built twice (c-tests.json): with and without X70MOD_DEBUG. */
#include "focal_ui.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

#define LAYERS 8u
#define ITEMS 64u
#define TEXT_BYTES 128u
#define ELEMENTS 32u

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

static void *test_allocate(unsigned int bytes) { return calloc(1, bytes); }
static void test_release(void *block) { free(block); }

enum request { NONE, RELAYOUT, INVALIDATE };

struct mover {
    unsigned int frames; /* motion frames left */
    unsigned int moves;
    enum request request;
    int at_end; /* ask only on the frame the motion ends */
};

static struct mover config;
/* What the run did: how often the motion callback ran, and where the layer
 * is in the tree afterwards. */
static unsigned int moved;
static float moved_to;
static uint32_t mover_id;

static int move(void *state, uint16_t layer, double now_ms)
{
    struct mover *mover = state;
    const int more = --mover->frames > 0;
    if (more) Focal_startMotionAt(layer, now_ms);
    ++mover->moves;
    ++moved;
    Focal_setLayerPosition(layer, (float)mover->moves, 0.0f);
    if (mover->at_end && more) return more;
    if (mover->request == RELAYOUT) Focal_relayout(mover);
    else if (mover->request == INVALIDATE) Focal_invalidateCurrent();
    return more;
}

static int place(void *state, uint16_t layer, double now_ms)
{
    const struct mover *mover = state;
    (void)now_ms;
    if (mover->frames) Focal_startMotion(layer);
    return 0;
}

static void screen(const void *context)
{
    (void)context;
    CLAY(CLAY_ID("motion-relayout-root"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        struct mover *mover = 0;
        FOCAL_COMPONENT(Mover) {
            mover = FOCAL_STATE(struct mover);
        }
        if (mover) {
            if (!mover->moves && !mover->frames) *mover = config;
            const Clay_ElementId id = CLAY_ID("mover");
            mover_id = id.id;
            FOCAL_LAYER(id, .layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10)}}) {}
            Focal_own(id.id, 0, move, place, mover);
        }
    }
}

/* Runs a three-frame motion and reports whether the toolkit error is set.
 * `moved` and `moved_to` say what the motion did. */
static int run(enum request request, int at_end)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    config = (struct mover){.frames = 3, .request = request, .at_end = at_end};
    moved = 0;
    moved_to = -1.0f;
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    if (!ui_storage || !clay_memory) return -1;
    memset(ui_storage, 0, Focal_storageSize());
    ui = Focal_create(ui_storage, Focal_storageSize());
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, 400, 240);
    if (Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks) != 0) return -1;
    Focal_setAllocator(ui, test_allocate, test_release);
    for (unsigned int frame = 0; frame < 6u; ++frame)
        (void)Focal_frame(ui, screen, 0, 1, 16.0 * frame);
    const uint16_t layer = Focal_Layer_find(&tree, mover_id);
    if (layer != FOCAL_LAYER_NONE) moved_to = tree.layers[layer].model.position_x;
    return Focal_error(ui) != 0;
}

#ifdef X70MOD_DEBUG
#define WHILE_MOVING 1
#else
#define WHILE_MOVING 0
#endif

/* The motion ran its three frames, each of which set the layer's position to
 * the frame's number: with or without the error, it is never cut short, and
 * a motion that never starts fails here. */
#define EXPECT_THREE_MOVES() do { \
    EXPECT_EQ(3u, moved); \
    EXPECT_EQ(3.0f, moved_to); \
} while (0)

UTEST(motion_relayout, relayout_while_moving)
{
    ASSERT_EQ(run(RELAYOUT, 0), WHILE_MOVING);
#ifdef X70MOD_DEBUG
    ASSERT_STREQ(Focal_errorName(ui), "Focal_relayout.motion");
#endif
    EXPECT_THREE_MOVES();
}

UTEST(motion_relayout, invalidate_while_moving)
{
    ASSERT_EQ(run(INVALIDATE, 0), WHILE_MOVING);
    EXPECT_THREE_MOVES();
}

UTEST(motion_relayout, relayout_as_motion_ends)
{
    ASSERT_EQ(run(RELAYOUT, 1), 0);
    EXPECT_THREE_MOVES();
}

UTEST(motion_relayout, properties_only)
{
    ASSERT_EQ(run(NONE, 0), 0);
    EXPECT_THREE_MOVES();
}

UTEST_MAIN();

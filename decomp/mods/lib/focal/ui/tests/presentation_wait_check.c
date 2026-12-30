/* Focal_startMotionWhenPresented: an owner waiting for the next presented
 * frame asks for no frame until that presentation arrives. */
#include "focal_ui.h"
#include <stdlib.h>

#include "utest.h"

static struct Focal_DLItem items[64];
static char text[64];
static struct Focal_Layer layers[8];
static struct Focal_DLSpan *compact[8];
static struct Focal_LayerMemo roots[8];
static struct Focal_Owner owners[8];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_UI *ui;
static void *ui_storage, *clay;
static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

/* The owner waits until `shown`, as navigation waits for its last frame. */
static int moves, shown;
static uint16_t waiter;
static int move(void *state, uint16_t layer, double now_ms)
{
    (void)state;
    (void)now_ms;
    ++moves;
    if (shown) return 0;
    Focal_startMotionWhenPresented(layer);
    return 0;
}
static int place(void *state, uint16_t layer, double now_ms)
{
    (void)state;
    (void)now_ms;
    waiter = layer;
    Focal_startMotion(layer);
    return 0;
}
static void screen(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("screen"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        FOCAL_LAYER(CLAY_ID("waiter"), .layout = {.sizing = {CLAY_SIZING_FIXED(10),
                                                             CLAY_SIZING_FIXED(10)}}) {}
        Focal_own(CLAY_ID("waiter").id, 0, move, place, 0);
    }
}

static double now;
static int frame(void)
{
    now += 18.33;
    return Focal_frame(ui, screen, 0, 1, now);
}
/* The renderer draws and scans out the captured pass. */
static void present(void)
{
    const struct Focal_FramePass *pass = Focal_captureFrame(ui);
    Focal_frameDrawn(ui, pass->sequence);
    Focal_framePresented(ui, (uint32_t)now);
}

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    Focal_DLArena_init(&arena, items, 64, text, 64);
    Focal_LayerTree_init(&tree, layers, 8, &arena, compact);
    uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, 100, 100);
    if (!clay) clay = malloc(Focal_LayerLayout_memorySize(32));
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    ui = Focal_create(ui_storage, Focal_storageSize());
    if (!ui || Focal_init(ui, &tree, owners, clay, 32, roots, &hooks)) return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    moves = shown = 0;
    now = 100;
    return 1;
}

UTEST(presentation_wait, no_frame_until_presented)
{
    ASSERT_TRUE(setup());
    (void)frame();
    (void)frame();
    ASSERT_TRUE(!Focal_error(ui) && moves == 1);
    /* Waiting: nothing is pending and frames run nothing on its account. */
    EXPECT_TRUE(!Focal_pending(ui) && Focal_presentationAwaited(ui));
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(frame());
    EXPECT_EQ(1, moves);
    /* The presentation the host reports steps it in the next frame. */
    present();
    EXPECT_TRUE(Focal_presentationAwaited(ui));
    (void)frame();
    EXPECT_EQ(2, moves);
    EXPECT_TRUE(Focal_presentationAwaited(ui));
    /* Waiting again until the next presentation; then it is done. */
    for (int i = 0; i < 3; ++i) (void)frame();
    EXPECT_EQ(2, moves);
    shown = 1;
    present();
    (void)frame();
    EXPECT_EQ(3, moves);
    EXPECT_TRUE(!Focal_pending(ui) && !Focal_presentationAwaited(ui));
    EXPECT_FALSE(Focal_error(ui));
}

static void wait_scoped(void *context)
{
    (void)context;
    Focal_startMotionWhenPresented(waiter);
}

UTEST(presentation_wait, acknowledged_before_waiting_runs_at_once)
{
    ASSERT_TRUE(setup());
    shown = 1;
    (void)frame();
    (void)frame();
    ASSERT_TRUE(moves == 1 && !Focal_presentationAwaited(ui));
    /* An acknowledgment published before the owner waits is followed by no
     * host step, so the owner runs in the next frame instead. */
    present();
    Focal_step(ui, wait_scoped, 0);
    EXPECT_TRUE(Focal_pending(ui));
    (void)frame();
    EXPECT_EQ(2, moves);
    EXPECT_TRUE(!Focal_pending(ui));
    EXPECT_FALSE(Focal_error(ui));
}

UTEST_MAIN()

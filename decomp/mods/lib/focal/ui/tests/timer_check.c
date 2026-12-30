#include "focal_timer.h"
#include <stdlib.h>

#include "utest.h"

static int *check_result;

static struct Focal_DLItem items[64];
static char text[64];
static struct Focal_Layer layers[8];
static struct Focal_DLSpan *compact[8];
static struct Focal_LayerMemo roots[8];
static struct Focal_Owner owners[8];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_UI *ui;
static void *ui_storage;
static int make_ui(void)
{
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    ui = Focal_create(ui_storage, Focal_storageSize());
    return ui != 0;
}
static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

static unsigned int fired, layouts;
static void expired(void *context);

struct timer_start_call {
    double now;
    unsigned int delay;
};
static void timer_start_scoped(void *context)
{
    const struct timer_start_call *call = context;
    Focal_Timer_start(CLAY_ID("hold").id, call->now, call->delay, expired, &fired);
}
static void start_timer(double now, unsigned int delay)
{
    const struct timer_start_call call = {now, delay};
    Focal_step(ui, timer_start_scoped, (void *)&call);
}

static void cancel_scoped(void *context)
{
    (void)context;
    Focal_Timer_cancel(CLAY_ID("hold").id);
}

static void expired(void *context) { ++*(unsigned int *)context; }
static void screen(const void *props)
{
    (void)props;
    ++layouts;
    CLAY(CLAY_ID("screen"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        Focal_Timer(CLAY_ID("hold"));
    }
}

UTEST(timer, deadline_release_unmount_and_clock_wrap)
{
    check_result = utest_result;
    struct Focal_LayerLayoutHooks hooks = {0};
    Focal_DLArena_init(&arena, items, 64, text, 64);
    Focal_LayerTree_init(&tree, layers, 8, &arena, compact);
    uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, 100, 100);
    void *clay = malloc(Focal_LayerLayout_memorySize(32));
    ASSERT_TRUE(make_ui());
    ASSERT_TRUE(!Focal_init(ui, &tree, owners, clay, 32, roots, &hooks));
    Focal_setAllocator(ui, test_allocate, test_release);
    Focal_frame(ui, screen, 0, 1, 100);
    ASSERT_TRUE(!Focal_error(ui) && layouts == 1);
    uint32_t at = 0;
    ASSERT_TRUE(!Focal_motionTime(ui, &at));
    start_timer(100, 1500);
    ASSERT_TRUE(Focal_pending(ui));
    /* The frame after the start learns the time; from then on the timer
     * asks for no frame until it. */
    Focal_frame(ui, screen, 0, 1, 99);
    ASSERT_TRUE(!fired && !Focal_pending(ui));
    ASSERT_TRUE(Focal_motionTime(ui, &at) && at == 1600);
    Focal_frame(ui, screen, 0, 1, 1599);
    ASSERT_TRUE(!fired && !Focal_pending(ui));
    ASSERT_TRUE(Focal_motionTime(ui, &at) && at == 1600);
    Focal_frame(ui, screen, 0, 1, 1600);
    ASSERT_TRUE(fired == 1 && !Focal_pending(ui) && layouts == 1);
    ASSERT_TRUE(!Focal_motionTime(ui, &at));
    Focal_frame(ui, screen, 0, 1, 1700);
    ASSERT_TRUE(fired == 1);
    start_timer(1700, 1500);
    Focal_step(ui, cancel_scoped, 0);
    Focal_frame(ui, screen, 0, 1, 3400);
    ASSERT_TRUE(fired == 1 && !Focal_pending(ui) && !Focal_motionTime(ui, &at));
    /* Starting again while it waits replaces the time. */
    start_timer(3400, 1000);
    Focal_frame(ui, screen, 0, 1, 3400);
    ASSERT_TRUE(Focal_motionTime(ui, &at) && at == 4400);
    start_timer(3500, 200);
    Focal_frame(ui, screen, 0, 1, 3500);
    ASSERT_TRUE(Focal_motionTime(ui, &at) && at == 3700);
    Focal_frame(ui, screen, 0, 1, 3700);
    ASSERT_TRUE(fired == 2 && !Focal_motionTime(ui, &at));
    Focal_frame(ui, screen, 0, 1, 4400);
    ASSERT_TRUE(fired == 2);
    /* A time past the clock's wrap. */
    start_timer(4294967290.0, 10);
    Focal_frame(ui, screen, 0, 1, 4294967290.0);
    ASSERT_TRUE(Focal_motionTime(ui, &at) && at == 4);
    Focal_frame(ui, screen, 0, 1, 3);
    ASSERT_TRUE(fired == 2);
    Focal_frame(ui, screen, 0, 1, 4);
    ASSERT_TRUE(fired == 3 && layouts == 1);
    start_timer(4, 10);
    Focal_frame(ui, screen, 0, 1, 4);
    ASSERT_TRUE(Focal_motionTime(ui, &at));
    Focal_reset(ui);
    ASSERT_TRUE(!Focal_motionTime(ui, &at));
    Focal_frame(ui, screen, 0, 1, 100);
    ASSERT_TRUE(fired == 3 && !Focal_pending(ui));
    free(clay);
}

UTEST_MAIN()

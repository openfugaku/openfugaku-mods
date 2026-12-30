/* Work records run on frame steps and wait for matching host signals. */
#include "focal_ui.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

#define LAYERS 8u
#define ITEMS 64u
#define TEXT_BYTES 128u
#define ELEMENTS 32u
#define CHANGE_SETTINGS 1u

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

struct work_state {
    unsigned int generation;
    int keep;
};

static unsigned int registration_generation;
static unsigned int work_calls;
static int missing_state;
static struct work_state *current_state;

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

static int work(void *context)
{
    ++work_calls;
    return ((struct work_state *)context)->keep;
}

struct keep_call { int keep; };
static void set_keep_step(void *context)
{
    const struct keep_call *call = context;
    struct work_state *state = current_state;
    if (!state) { missing_state = 1; return; }
    if (state) state->keep = call->keep;
}

static void set_keep(int keep)
{
    const struct keep_call call = {keep};
    Focal_step(ui, set_keep_step, (void *)&call);
}

static void screen(const void *context)
{
    const int *shown = context;
    current_state = 0;
    CLAY(CLAY_ID("work-check-root"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        if (*shown) {
            struct work_state *state;
            FOCAL_COMPONENT(WorkState) {
                state = FOCAL_STATE(struct work_state);
            }
            current_state = state;
            if (state && state->generation != registration_generation) {
                state->generation = registration_generation;
                state->keep = 1;
                Focal_work(state, CHANGE_SETTINGS, work);
            }
        }
    }
}

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    if (!ui_storage || !clay_memory) return 0;
    ui = Focal_create(ui_storage, Focal_storageSize());
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, 400, 240);
    if (Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks) != 0)
        return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    return 1;
}

UTEST(ui_work, runs_on_frame_signal_and_reclaims)
{
    int shown = 1;
    uint32_t revision = 1;
    ASSERT_TRUE(setup());
    registration_generation = 1;
    work_calls = 0;
    missing_state = 0;

    ASSERT_TRUE(Focal_frame(ui, screen, &shown, revision, 0));
    ASSERT_EQ(work_calls, 0);
    ASSERT_TRUE(Focal_pending(ui));
    (void)Focal_frame(ui, screen, &shown, revision, 16);
    ASSERT_EQ(work_calls, 1);
    ASSERT_TRUE(!Focal_pending(ui));

    /* A pending layout is not a component work wakeup. */
    Focal_invalidate(ui);
    ASSERT_TRUE(Focal_pending(ui));
    ASSERT_TRUE(!Focal_workPending(ui));
    Focal_signal(ui, CHANGE_SETTINGS);
    ASSERT_TRUE(Focal_pending(ui));
    ASSERT_TRUE(Focal_workPending(ui));
    (void)Focal_frame(ui, screen, &shown, revision, 32);
    ASSERT_EQ(work_calls, 2);
    ASSERT_TRUE(!Focal_pending(ui));

    set_keep(0);
    Focal_signal(ui, CHANGE_SETTINGS);
    (void)Focal_frame(ui, screen, &shown, revision, 48);
    ASSERT_EQ(work_calls, 3);
    ASSERT_TRUE(!Focal_pending(ui));
    Focal_signal(ui, CHANGE_SETTINGS);
    (void)Focal_frame(ui, screen, &shown, revision, 64);
    ASSERT_EQ(work_calls, 3);

    set_keep(1);
    ++registration_generation;
    (void)Focal_frame(ui, screen, &shown, ++revision, 80);
    ASSERT_TRUE(Focal_pending(ui));
    (void)Focal_frame(ui, screen, &shown, revision, 96);
    ASSERT_EQ(work_calls, 4);

    shown = 0;
    (void)Focal_frame(ui, screen, &shown, ++revision, 112);
    ASSERT_TRUE(!Focal_pending(ui));
    Focal_signal(ui, CHANGE_SETTINGS);
    ASSERT_TRUE(!Focal_pending(ui));
    (void)Focal_frame(ui, screen, &shown, revision, 128);
    ASSERT_EQ(work_calls, 4);
    ASSERT_TRUE(!Focal_error(ui));
    ASSERT_TRUE(!missing_state);

    free(clay_memory);
    clay_memory = 0;
}

/* Table slots a work query and a work pass visit. */
static unsigned int work_slots(double now_ms)
{
    const unsigned int before = Focal_frameWork.table_slots;
    (void)Focal_workPending(ui);
    Focal_runWork(ui, now_ms);
    return Focal_frameWork.table_slots - before;
}

UTEST(ui_work, a_pass_with_nothing_wanted_visits_no_record)
{
    int shown = 1;
    ASSERT_TRUE(setup());
    ++registration_generation;
    work_calls = 0;
    (void)Focal_frame(ui, screen, &shown, 1, 0);
    EXPECT_NE(work_slots(16), 0u);
    ASSERT_EQ(work_calls, 1u);

    EXPECT_EQ(work_slots(32), 0u);
    /* A signal only others would want. */
    Focal_signal(ui, CHANGE_SETTINGS << 1);
    EXPECT_EQ(work_slots(48), 0u);
    ASSERT_EQ(work_calls, 1u);
    Focal_signal(ui, CHANGE_SETTINGS);
    EXPECT_NE(work_slots(64), 0u);
    ASSERT_EQ(work_calls, 2u);
    EXPECT_EQ(work_slots(80), 0u);

    /* A suspended subscriber keeps its subscription. */
    const uint16_t root = 0;
    Focal_suspendSubtree(ui, root, 77u);
    Focal_signal(ui, CHANGE_SETTINGS << 1);
    (void)work_slots(96);
    Focal_resumeSubtree(ui, 77u);
    Focal_signal(ui, CHANGE_SETTINGS);
    EXPECT_NE(work_slots(112), 0u);
    ASSERT_EQ(work_calls, 3u);
    ASSERT_TRUE(!Focal_error(ui));

    free(clay_memory);
    clay_memory = 0;
}

/* Placement queue: owners queued while the phase runs run in it. */
struct placer {
    unsigned int calls;
    uint16_t layer;
    int requeue_first; /* queue placer 0 again after it ran */
    int requeue_self;
    int more;
};
static struct placer placers[2];

static int placer_respond(void *state, uint16_t layer, const struct Focal_Event *event)
{
    (void)state;
    (void)layer;
    (void)event;
    return 0;
}

static int place_counted(void *state, uint16_t layer, double now_ms)
{
    struct placer *placer = state;
    (void)now_ms;
    placer->layer = layer;
    ++placer->calls;
    if (placer->requeue_self) Focal_setNeedsPlace(layer);
    if (placer->requeue_first) Focal_setNeedsPlace(placers[0].layer);
    return placer->more;
}

static void placers_page(const void *context)
{
    (void)context;
    CLAY(CLAY_ID("placer-root"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        for (uint32_t i = 0; i < 2u; ++i) {
            const uint32_t id = CLAY_IDI("placer", i).id;
            Focal_own(id, placer_respond, 0, place_counted, &placers[i]);
            FOCAL_LAYER(((Clay_ElementId){.id = id}),
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(10)}}) {}
        }
    }
}

static int placers_frame(void)
{
    if (!setup()) return 0;
    (void)Focal_frame(ui, placers_page, 0, 1, 0);
    return !Focal_error(ui);
}

static void free_clay(void)
{
    free(clay_memory);
    clay_memory = 0;
}

UTEST(ui_queue, owner_queued_again_after_it_ran_runs_in_the_phase)
{
    memset(placers, 0, sizeof placers);
    placers[1].requeue_first = 1;
    ASSERT_TRUE(placers_frame());
    EXPECT_EQ(placers[0].calls, 2u);
    EXPECT_EQ(placers[1].calls, 1u);
    EXPECT_EQ(Focal_placementPending(ui), 0);
    free_clay();
}

UTEST(ui_queue, running_owner_queueing_itself_runs_once)
{
    memset(placers, 0, sizeof placers);
    placers[0].requeue_self = 1;
    ASSERT_TRUE(placers_frame());
    EXPECT_EQ(placers[0].calls, 1u);
    EXPECT_EQ(placers[1].calls, 1u);
    EXPECT_EQ(Focal_placementPending(ui), 0);
    free_clay();
}

UTEST(ui_queue, owner_that_ran_twice_with_work_left_waits_once)
{
    memset(placers, 0, sizeof placers);
    placers[0].more = 1;
    placers[1].requeue_first = 1;
    ASSERT_TRUE(placers_frame());
    EXPECT_EQ(placers[0].calls, 2u);
    EXPECT_EQ(Focal_placementPending(ui), 1);
    (void)Focal_frame(ui, placers_page, 0, 1, 16);
    EXPECT_EQ(placers[0].calls, 3u);
    free_clay();
}

UTEST_MAIN();

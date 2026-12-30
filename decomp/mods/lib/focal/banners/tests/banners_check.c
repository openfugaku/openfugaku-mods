/* Exercise topic updates, UI-task outcomes, timers and banner layout. */
#include "focal_banners.h"
#include "focal_display_list.h"
#include "x70_glyphs.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "utest.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#define LAYERS 16u
#define ITEMS 256u
#define TEXT_BYTES 256u
#define ELEMENTS 128u
#define WIDTH 720.0f
#define HEIGHT 480.0f

struct BannerProps {
    unsigned int id;
    float width, height;
    unsigned char red, green, blue;
};

struct OutcomeLog {
    unsigned int count;
    enum Focal_BannerOutcome outcome;
    const char *topic;
    int had_context;
};

static struct Focal_DLItem items[ITEMS];
static char text[TEXT_BYTES];
static struct Focal_Layer layers[LAYERS];
static struct Focal_DLSpan *compact[LAYERS];
static struct Focal_LayerMemo roots[LAYERS];
static struct Focal_Owner owners[LAYERS];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_UI *ui;
static void *ui_storage, *clay_memory;
static struct x70_glyphs glyph_cache;
static unsigned int revision;
static double now_ms;
static uint32_t box_ids[8];

void FM_FocalHost_changed(void) { ++revision; }

static void *test_allocate(unsigned int bytes) { return malloc(bytes); }
static void test_release(void *block) { free(block); }

static void banner_component(const void *opaque)
{
    const struct BannerProps *props = opaque;
    FOCAL_COMPONENT(TestBanner) {
        Clay_ElementId box = FOCAL_ID("box");
        assert(props->id < sizeof box_ids / sizeof box_ids[0]);
        box_ids[props->id] = box.id;
        CLAY(box, {
            .layout = {.sizing = {CLAY_SIZING_FIXED(props->width),
                                  CLAY_SIZING_FIXED(props->height)}},
            .backgroundColor = {props->red, props->green, props->blue, 255}}) {}
    }
}

static void outcome(const char *topic, enum Focal_BannerOutcome result, void *opaque)
{
    struct OutcomeLog *log = opaque;
    ++log->count;
    log->outcome = result;
    log->topic = topic;
    log->had_context = Focal_hasContext();
}

static struct Focal_Banner make_banner(const char *topic,
                                       enum Focal_BannerPlacement placement,
                                       unsigned int duration_ms,
                                       const struct BannerProps *props,
                                       struct OutcomeLog *log)
{
    return (struct Focal_Banner){
        .topic = topic,
        .placement = placement,
        .duration_ms = duration_ms,
        .component = banner_component,
        .props = props,
        .props_bytes = sizeof *props,
        .outcome = outcome,
        .context = log,
    };
}

static void root(const void *opaque)
{
    (void)opaque;
    FOCAL_COMPONENT(TestRoot) { Focal_Banners(); }
}

/* Stands in for a caller that preempts the UI task: it runs inside the
 * banner pass, where the service used to hold its table lock. A spin here
 * would hang this check until its timeout, and fail it. */
static int probe_armed;
static struct BannerProps probe_props;
static struct OutcomeLog probe_log;

void Focal_bannersPreemptProbe(void)
{
    struct Focal_Banner banner;
    if (!probe_armed) return;
    probe_armed = 0;
    banner = make_banner("preempted", FOCAL_BANNER_COLUMN, 0, &probe_props, &probe_log);
    assert(Focal_bannerRaise(&banner) == 0);
    assert(Focal_BannersShown());
    Focal_bannerDismiss("existing");
}

static int followup_armed;
static struct BannerProps followup_props;
static struct OutcomeLog followup_log;

static void raising_outcome(const char *topic, enum Focal_BannerOutcome result, void *opaque)
{
    if (followup_armed) {
        struct Focal_Banner banner;
        followup_armed = 0;
        banner = make_banner("followup", FOCAL_BANNER_COLUMN, 0, &followup_props,
                             &followup_log);
        assert(Focal_bannerRaise(&banner) == 0);
    }
    outcome(topic, result, opaque);
}

static void frame(double time_ms)
{
    now_ms = time_ms;
    Focal_LayerTree_compact(&tree);
    (void)Focal_frame(ui, root, 0, ++revision, now_ms);
    (void)Focal_frame(ui, root, 0, revision, now_ms);
    assert(!Focal_error(ui) && !Focal_layoutError(ui));
}

static uint32_t rgba(const struct BannerProps *props)
{
    return (uint32_t)props->red | (uint32_t)props->green << 8 |
        (uint32_t)props->blue << 16 | 0xff000000u;
}

static const struct Focal_DLItem *find_rect(uint32_t color)
{
    uint16_t layer_index = Focal_Layer_find(&tree, 1);
    unsigned int i;
    assert(layer_index != FOCAL_LAYER_NONE);
    const struct Focal_Layer *layer = &layers[layer_index];
    for (i = 0; i < layer->model.content.count; ++i) {
        const struct Focal_DLItem *item = &items[layer->model.content.first + i];
        if (FOCAL_DL_OP(item) == FOCAL_DL_RECT && item->rgba == color) return item;
    }
    return 0;
}

static void expect_rect(const struct BannerProps *props, int x, int y)
{
    const struct Focal_DLItem *item = find_rect(rgba(props));
    assert(item);
    assert(item->x == x * FOCAL_DL_SUBPIXEL);
    assert(item->y == y * FOCAL_DL_SUBPIXEL);
    assert(item->w == (int)(props->width * FOCAL_DL_SUBPIXEL));
    assert(item->h == (int)(props->height * FOCAL_DL_SUBPIXEL));
}

static void setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {
        .measure = Focal_LayerLayout_measureGlyphs,
        .measure_context = &glyph_cache,
    };
    if (!ui_storage) ui_storage = calloc(1, Focal_storageSize());
    if (!clay_memory) clay_memory = malloc(Focal_LayerLayout_memorySize(ELEMENTS));
    assert(ui_storage && clay_memory);
    if (!ui) ui = Focal_create(ui_storage, Focal_storageSize());
    else Focal_reset(ui);
    assert(ui);
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    uint16_t layer = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    assert(layer != FOCAL_LAYER_NONE);
    Focal_Layer_setFrame(&tree, layer, 0, 0, WIDTH, HEIGHT);
    assert(!Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks));
    Focal_setAllocator(ui, test_allocate, test_release);
}

UTEST(banners, topic_updates_copy_props_and_preserve_identity)
{
    (void)utest_result;
    setup();
    struct OutcomeLog log = {0};
    struct BannerProps first = {0, 80, 24, 10, 20, 30};
    struct BannerProps update = {0, 120, 28, 40, 50, 60};
    struct Focal_Banner banner = make_banner("same-topic", FOCAL_BANNER_COLUMN,
                                             0, &first, &log);
    assert(Focal_bannerRaise(0) == -1);
    banner.props_bytes = FOCAL_BANNER_PROPS_MAX + 1;
    assert(Focal_bannerRaise(&banner) == -1);
    banner = make_banner("same-topic", FOCAL_BANNER_COLUMN, 0, &first, &log);
    assert(Focal_bannerRaise(&banner) == 0);
    assert(Focal_BannersShown());
    frame(0);
    expect_rect(&first, 320, 120);
    const uint32_t before = box_ids[0];

    banner = make_banner("same-topic", FOCAL_BANNER_COLUMN, 0, &update, &log);
    assert(Focal_bannerRaise(&banner) == 0);
    memset(&update, 0xa5, sizeof update);
    frame(16);
    struct BannerProps expected = {0, 120, 28, 40, 50, 60};
    expect_rect(&expected, 300, 120);
    assert(box_ids[0] == before);
    assert(log.count == 0);

    Focal_bannerDismiss("same-topic");
    assert(Focal_BannersShown());
    frame(32);
    assert(!Focal_BannersShown());
    assert(log.count == 1 && log.outcome == FOCAL_BANNER_DISMISSED);
    assert(!strcmp(log.topic, "same-topic") && log.had_context);
}

UTEST(banners, timeout_and_screen_replacement_settle_on_ui_task)
{
    (void)utest_result;
    setup();
    struct OutcomeLog log = {0};
    struct BannerProps timed_props = {1, 80, 24, 70, 80, 90};
    struct Focal_Banner timed = make_banner("timed", FOCAL_BANNER_COLUMN,
                                            50, &timed_props, &log);
    assert(Focal_bannerRaise(&timed) == 0);
    frame(100);
    expect_rect(&timed_props, 320, 120);
    uint32_t due = 0;
    assert(!Focal_pending(ui));
    assert(Focal_motionTime(ui, &due) && due == 150);
    frame(149);
    assert(log.count == 0 && Focal_BannersShown());
    assert(!Focal_pending(ui));
    frame(150);
    assert(log.count == 1 && log.outcome == FOCAL_BANNER_TIMED_OUT);
    assert(!strcmp(log.topic, "timed") && log.had_context);
    assert(!Focal_BannersShown());

    struct BannerProps screen_a = {2, 100, 24, 100, 110, 120};
    struct BannerProps screen_b = {3, 100, 24, 130, 140, 150};
    struct Focal_Banner a = make_banner("screen-a", FOCAL_BANNER_SCREEN,
                                        0, &screen_a, &log);
    struct Focal_Banner b = make_banner("screen-b", FOCAL_BANNER_SCREEN,
                                        0, &screen_b, &log);
    assert(Focal_bannerRaise(&a) == 0);
    frame(200);
    expect_rect(&screen_a, 310, 228);
    assert(Focal_bannerRaise(&b) == 0);
    frame(216);
    expect_rect(&screen_b, 310, 228);
    assert(log.count == 2 && log.outcome == FOCAL_BANNER_REPLACED);
    assert(!strcmp(log.topic, "screen-a") && log.had_context);
    Focal_bannerDismiss("screen-b");
    frame(232);
    assert(log.count == 3 && log.outcome == FOCAL_BANNER_DISMISSED);
}

UTEST(banners, columns_stack_and_alerts_center)
{
    (void)utest_result;
    setup();
    struct OutcomeLog log = {0};
    struct BannerProps column_a = {4, 80, 24, 160, 20, 20};
    struct BannerProps column_b = {5, 80, 24, 20, 160, 20};
    struct Focal_Banner a = make_banner("column-a", FOCAL_BANNER_COLUMN,
                                        0, &column_a, &log);
    struct Focal_Banner b = make_banner("column-b", FOCAL_BANNER_COLUMN,
                                        0, &column_b, &log);
    assert(Focal_bannerRaise(&a) == 0 && Focal_bannerRaise(&b) == 0);
    frame(300);
    expect_rect(&column_a, 320, 120);
    expect_rect(&column_b, 320, 152);
    Focal_bannerDismiss("column-a");
    frame(316);
    expect_rect(&column_b, 320, 120);
    Focal_bannerDismiss("column-b");
    frame(332);

    struct BannerProps alert_a = {6, 100, 24, 200, 30, 30};
    struct BannerProps alert_b = {7, 120, 24, 30, 200, 30};
    a = make_banner("alert-a", FOCAL_BANNER_ALERTS, 0, &alert_a, &log);
    b = make_banner("alert-b", FOCAL_BANNER_ALERTS, 0, &alert_b, &log);
    assert(Focal_bannerRaise(&a) == 0 && Focal_bannerRaise(&b) == 0);
    frame(348);
    expect_rect(&alert_a, 244, 120);
    expect_rect(&alert_b, 356, 120);
    Focal_bannerDismiss("alert-a");
    Focal_bannerDismiss("alert-b");
    frame(364);
    assert(!Focal_BannersShown());
}

UTEST(banners, preempting_caller_queues_instead_of_waiting)
{
    (void)utest_result;
    setup();
    struct OutcomeLog log = {0};
    struct BannerProps existing = {0, 80, 24, 200, 10, 10};
    struct Focal_Banner banner = make_banner("existing", FOCAL_BANNER_COLUMN,
                                             0, &existing, &log);
    probe_props = (struct BannerProps){1, 120, 24, 10, 200, 10};
    assert(Focal_bannerRaise(&banner) == 0);
    frame(0);
    expect_rect(&existing, 320, 120);

    probe_armed = 1;
    frame(16);
    assert(!probe_armed);
    frame(32);
    expect_rect(&probe_props, 300, 120);
    assert(!find_rect(rgba(&existing)));
    assert(log.count == 1 && log.outcome == FOCAL_BANNER_DISMISSED);
    assert(!strcmp(log.topic, "existing"));
    Focal_bannerDismiss("preempted");
    frame(48);
    assert(!Focal_BannersShown());
}

UTEST(banners, outcome_callback_may_raise_from_the_ui_task)
{
    (void)utest_result;
    setup();
    struct OutcomeLog log = {0};
    struct BannerProps closing = {0, 80, 24, 20, 200, 20};
    struct Focal_Banner banner = make_banner("closing", FOCAL_BANNER_COLUMN,
                                             0, &closing, &log);
    followup_props = (struct BannerProps){1, 100, 24, 20, 20, 200};
    banner.outcome = raising_outcome;
    assert(Focal_bannerRaise(&banner) == 0);
    frame(0);
    expect_rect(&closing, 320, 120);

    followup_armed = 1;
    Focal_bannerDismiss("closing");
    frame(16);
    assert(!followup_armed);
    frame(32);
    expect_rect(&followup_props, 310, 120);
    assert(log.count == 1 && log.outcome == FOCAL_BANNER_DISMISSED);
    Focal_bannerDismiss("followup");
    frame(48);
    assert(!Focal_BannersShown());
}

UTEST(banners, shown_besides_ignores_only_the_named_topic)
{
    (void)utest_result;
    setup();
    struct OutcomeLog log = {0};
    struct BannerProps props = {0, 80, 24, 10, 20, 30};
    struct Focal_Banner banner = make_banner("own", FOCAL_BANNER_SCREEN, 0, &props, &log);
    assert(!Focal_bannersShownBesides("own"));
    assert(Focal_bannerRaise(&banner) == 0);
    assert(!Focal_bannersShownBesides("own"));
    assert(Focal_bannersShownBesides("other"));
    frame(0);
    assert(!Focal_bannersShownBesides("own"));
    banner = make_banner("toast", FOCAL_BANNER_COLUMN, 0, &props, &log);
    assert(Focal_bannerRaise(&banner) == 0);
    assert(Focal_bannersShownBesides("own"));
    frame(16);
    assert(Focal_bannersShownBesides("own"));
    Focal_bannerDismiss("toast");
    Focal_bannerDismiss("own");
    frame(32);
    assert(!Focal_bannersShownBesides("own") && !Focal_BannersShown());
}

UTEST_MAIN()

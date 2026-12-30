/* Identity scopes and FOCAL_STATE records: zeroed on first use, kept while
 * requested, reclaimed when a pass of their layer stops, distinct under keys
 * and component scopes, and an error naming the component when one identity
 * is declared twice in a pass. The theme context reaches memo sublayers and
 * is part of their key. */
#include "focal_ui.h"
#include "../ui_internal.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

#define LAYERS 8u
#define ITEMS 64u
#define TEXT_BYTES 128u
#define ELEMENTS 64u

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
static unsigned int allocated, released, cleaned;

static void *count_allocate(unsigned int bytes) { ++allocated; return malloc(bytes); }
static void count_release(void *block) { ++released; free(block); }

struct counter { unsigned int passes; };
struct screen_props {
    unsigned int rows;
    int shown, twice;
    struct counter *row_state[4];
    struct counter *component_state[2];
    uint32_t panel_id[2];
};

static void counted_cleanup(void *state) { (void)state; ++cleaned; }

#define CLEANUP_ROWS 10u

struct cleanup_counter { unsigned int passes; };
struct cleanup_props {
    unsigned int rows;
    int show;
};

static unsigned int record_cleanups, slot_cleanups;
static unsigned int reentrant_checks, reentrant_errors;
static unsigned int bad_pointer_errors;
static const char *bad_pointer_name;

static void record_cleanup(void *state) { (void)state; ++record_cleanups; }
static void slot_cleanup(void *state) { (void)state; ++slot_cleanups; }

/* A record's cleanup may not register on itself: it is no longer live. */
static void reentrant_cleanup(void *state)
{
    Focal_clearError(ui);
    Focal_onCleanup(state, counted_cleanup);
    ++reentrant_checks;
    if (Focal_error(ui) && Focal_errorName(ui) &&
        !strcmp(Focal_errorName(ui), "Focal_onCleanup"))
        ++reentrant_errors;
}

static unsigned int work_runs, work_owed;
static int counted_work(void *state)
{
    (void)state;
    ++work_runs;
    return work_owed;
}

/* Registers work on its record each pass it is declared. */
static void working_screen(const void *context)
{
    (void)context;
    CLAY(CLAY_ID("working-root"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        FOCAL_COMPONENT(Worker) {
            struct counter *counter = FOCAL_STATE(struct counter);
            if (counter && !counter->passes++) Focal_work(counter, 1u, counted_work);
        }
    }
}

static void row_component(struct screen_props *p, unsigned int index)
{
    FOCAL_COMPONENT(Row) {
        struct counter *counter = FOCAL_STATE(struct counter);
        if (counter) {
            if (!counter->passes) Focal_onCleanup(counter, counted_cleanup);
            ++counter->passes;
        }
        p->row_state[index] = counter;
    }
}

static void panel_component(struct screen_props *p, unsigned int which)
{
    FOCAL_COMPONENT(Panel) {
        p->component_state[which] = FOCAL_STATE(struct counter);
        p->panel_id[which] = FOCAL_ID("panel").id;
        CLAY(FOCAL_ID("panel"), {.layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10)}}}) {}
    }
}

static void screen(const void *context)
{
    struct screen_props *p = (struct screen_props *)context;
    CLAY(CLAY_ID("identity-root"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        if (p->shown) {
            for (unsigned int i = 0; i < p->rows; ++i) FOCAL_KEYED(i) row_component(p, i);
            FOCAL_KEYED("first") panel_component(p, 0);
            FOCAL_KEYED("second") panel_component(p, 1);
            if (p->twice) {
                FOCAL_KEYED(9) row_component(p, 2);
                FOCAL_KEYED(9) row_component(p, 3);
            }
        }
    }
}

static void cleanup_row(const struct cleanup_props *p, unsigned int index)
{
    (void)p;
    FOCAL_COMPONENT(CleanupRow) {
        struct cleanup_counter *record = FOCAL_STATE(struct cleanup_counter);
        struct cleanup_counter *slot = 0;
        FOCAL_COMPONENT(CleanupSlot) {
            FOCAL_KEYED(index) slot = FOCAL_STATE(struct cleanup_counter);
        }
        if (record && !record->passes) {
            record->passes = 1;
            Focal_onCleanup(record, record_cleanup);
        }
        if (slot && !slot->passes) {
            slot->passes = 1;
            Focal_onCleanup(slot, slot_cleanup);
        }
    }
}

static void cleanup_page(const void *context)
{
    const struct cleanup_props *p = context;
    if (!p->show) return;
    for (unsigned int i = 0; i < p->rows; ++i)
        FOCAL_KEYED(i) cleanup_row(p, i);
}

static void reentrant_row(void)
{
    FOCAL_COMPONENT(ReentrantRow) {
        struct cleanup_counter *record = FOCAL_STATE(struct cleanup_counter);
        struct cleanup_counter *slot = 0;
        FOCAL_COMPONENT(ReentrantSlot) {
            slot = FOCAL_STATE(struct cleanup_counter);
        }
        if (record && !record->passes) {
            record->passes = 1;
            Focal_onCleanup(record, reentrant_cleanup);
        }
        if (slot && !slot->passes) {
            slot->passes = 1;
            Focal_onCleanup(slot, reentrant_cleanup);
        }
    }
}

static void reentrant_page(const void *context)
{
    const int *show = context;
    if (*show) reentrant_row();
}

static void bad_pointer_page(const void *context)
{
    int local;
    (void)context;
    Focal_clearError(ui);
    Focal_onCleanup(&local, counted_cleanup);
    bad_pointer_errors += Focal_error(ui) != 0;
    bad_pointer_name = Focal_errorName(ui);
}

static const int theme_a = 1, theme_b = 2;
static const struct Focal_Theme *seen_root, *seen_memo, *seen_after;
static unsigned int memo_runs;
struct theme_props { const struct Focal_Theme *theme; };
struct memo_props { int value; };
static const struct memo_props memo_props = {7};

static void memo_component(struct memo_props props)
{
    (void)props;
    ++memo_runs;
    seen_memo = Focal_theme();
    CLAY(CLAY_ID("memo-body"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
}
FOCAL_MEMOIZABLE(memo_component, struct memo_props)

static void themed_screen(const void *context)
{
    const struct theme_props *p = context;
    FOCAL_THEME(p->theme) {
        seen_root = Focal_theme();
        CLAY(CLAY_ID("themed-root"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
            FOCAL_LAYER_MEMO(CLAY_ID("memo"), memo_component, &memo_props,
                             .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}});
        }
    }
    seen_after = Focal_theme();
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
    if (Focal_init(ui, &tree, owners, clay_memory, ELEMENTS, roots, &hooks))
        return 0;
    Focal_setAllocator(ui, count_allocate, count_release);
    return 1;
}

UTEST(ui_identity, records_follow_scopes_and_passes)
{
    struct screen_props p = {.rows = 2, .shown = 1};
    uint32_t revision = 1;
    ASSERT_TRUE(setup());
    allocated = released = cleaned = 0;

    ASSERT_TRUE(Focal_frame(ui, screen, &p, revision, 0));
    ASSERT_TRUE(!Focal_error(ui));
    ASSERT_TRUE(p.row_state[0] && p.row_state[1] && p.row_state[0] != p.row_state[1]);
    ASSERT_EQ(p.row_state[0]->passes, 1u);
    /* One component under two string keys: two records and two element names. */
    ASSERT_TRUE(p.component_state[0] && p.component_state[0] != p.component_state[1]);
    ASSERT_TRUE(p.panel_id[0] && p.panel_id[0] != p.panel_id[1]);
    ASSERT_EQ(allocated, 4u);
    struct counter *first = p.row_state[0];
    const uint32_t panel = p.panel_id[0];

    /* A later pass gets the same records and names. */
    (void)Focal_frame(ui, screen, &p, ++revision, 16);
    ASSERT_TRUE(p.row_state[0] == first);
    ASSERT_EQ(first->passes, 2u);
    ASSERT_EQ(p.panel_id[0], panel);
    ASSERT_EQ(allocated, 4u);

    /* A row no longer declared is reclaimed after that pass, with its cleanup. */
    p.rows = 1;
    (void)Focal_frame(ui, screen, &p, ++revision, 32);
    ASSERT_EQ(released, 1u);
    ASSERT_EQ(cleaned, 1u);

    /* A branch shown again comes back zeroed. */
    p.rows = 2;
    (void)Focal_frame(ui, screen, &p, ++revision, 48);
    ASSERT_EQ(p.row_state[1]->passes, 1u);

    /* One identity declared twice in a pass is an error naming the component. */
    p.twice = 1;
    (void)Focal_frame(ui, screen, &p, ++revision, 64);
    ASSERT_TRUE(Focal_error(ui));
    ASSERT_TRUE(Focal_errorName(ui) && !strcmp(Focal_errorName(ui), "Row"));

    /* Reset frees every record. */
    Focal_reset(ui);
    ASSERT_EQ(released, allocated);

    free(clay_memory);
    clay_memory = 0;
    free(ui_storage);
    ui_storage = 0;
}

UTEST(ui_identity, theme_reaches_memo_layers)
{
    const struct Focal_Theme *a = (const struct Focal_Theme *)&theme_a;
    const struct Focal_Theme *b = (const struct Focal_Theme *)&theme_b;
    struct theme_props p = {a};
    uint32_t revision = 1;
    ASSERT_TRUE(setup());
    memo_runs = 0;

    ASSERT_TRUE(Focal_frame(ui, themed_screen, &p, revision, 0));
    ASSERT_TRUE(seen_root == a && seen_memo == a && seen_after == 0);
    ASSERT_EQ(memo_runs, 1u);

    /* The same theme keeps the memo layer. */
    (void)Focal_frame(ui, themed_screen, &p, ++revision, 16);
    ASSERT_EQ(memo_runs, 1u);

    /* Another theme lays it out again, with that theme. */
    p.theme = b;
    (void)Focal_frame(ui, themed_screen, &p, ++revision, 32);
    ASSERT_EQ(memo_runs, 2u);
    ASSERT_TRUE(seen_memo == b);
    ASSERT_TRUE(!Focal_error(ui));

    Focal_reset(ui);
    free(clay_memory);
    clay_memory = 0;
    free(ui_storage);
    ui_storage = 0;
}

UTEST(ui_identity, records_take_work)
{
    uint32_t revision = 1;
    ASSERT_TRUE(setup());
    work_runs = 0;
    work_owed = 1;
    ASSERT_TRUE(Focal_frame(ui, working_screen, 0, revision, 0));
    ASSERT_TRUE(!Focal_error(ui));
    /* Registered work runs on the next frame step. */
    (void)Focal_frame(ui, working_screen, 0, revision, 16);
    ASSERT_EQ(work_runs, 1u);
    /* Owed work runs again after a signal it wakes on, until it returns zero. */
    Focal_signal(ui, 1u);
    (void)Focal_frame(ui, working_screen, 0, revision, 32);
    ASSERT_EQ(work_runs, 2u);
    work_owed = 0;
    Focal_signal(ui, 1u);
    (void)Focal_frame(ui, working_screen, 0, revision, 48);
    Focal_signal(ui, 1u);
    (void)Focal_frame(ui, working_screen, 0, revision, 64);
    ASSERT_EQ(work_runs, 3u);
    ASSERT_TRUE(!Focal_error(ui));

    Focal_reset(ui);
    free(clay_memory);
    clay_memory = 0;
    free(ui_storage);
    ui_storage = 0;
}

UTEST(ui_identity, cleanups_live_in_their_records)
{
    struct cleanup_props p = {.rows = CLEANUP_ROWS, .show = 1};
    ASSERT_TRUE(setup());
    record_cleanups = slot_cleanups = 0;

    ASSERT_TRUE(Focal_frame(ui, cleanup_page, &p, 1, 0));
    ASSERT_TRUE(!Focal_error(ui));
    ASSERT_EQ(record_cleanups, 0u);
    ASSERT_EQ(slot_cleanups, 0u);

    /* Reclaiming runs each record's cleanup once, then frees it. */
    p.show = 0;
    (void)Focal_frame(ui, cleanup_page, &p, 2, 16);
    ASSERT_TRUE(!Focal_error(ui));
    ASSERT_EQ(record_cleanups, CLEANUP_ROWS);
    ASSERT_EQ(slot_cleanups, CLEANUP_ROWS);

    /* Declared again, they are new records with new cleanups. */
    p.show = 1;
    (void)Focal_frame(ui, cleanup_page, &p, 3, 32);
    ASSERT_TRUE(!Focal_error(ui));
    ASSERT_EQ(record_cleanups, CLEANUP_ROWS);
    ASSERT_EQ(slot_cleanups, CLEANUP_ROWS);

    Focal_reset(ui);
    ASSERT_EQ(record_cleanups, 2 * CLEANUP_ROWS);
    ASSERT_EQ(slot_cleanups, 2 * CLEANUP_ROWS);

    /* Nothing is left to clean up. */
    Focal_reset(ui);
    ASSERT_EQ(record_cleanups, 2 * CLEANUP_ROWS);
    ASSERT_EQ(slot_cleanups, 2 * CLEANUP_ROWS);

    free(clay_memory);
    clay_memory = 0;
    free(ui_storage);
    ui_storage = 0;
}

/* Most of the record table: 100 records of a page, whose layer goes away for a
 * while, among 100 of the screen's. */
#define PAGE_ROWS 100u
#define PAGE_ID CLAY_ID("suspended page")

static struct counter *page_row[PAGE_ROWS], *screen_row[PAGE_ROWS];

static void keyed_rows(struct counter **rows)
{
    for (unsigned int i = 0; i < PAGE_ROWS; ++i) FOCAL_KEYED(i) {
        FOCAL_COMPONENT(KeyedRow) {
            rows[i] = FOCAL_STATE(struct counter);
            if (rows[i]) ++rows[i]->passes;
        }
    }
}

struct page_props { unsigned int revision; };
static void page_rows(struct page_props props) { (void)props; keyed_rows(page_row); }
FOCAL_MEMOIZABLE(page_rows, struct page_props)

static void paged_screen(const void *context)
{
    const struct page_props props = {*(const unsigned int *)context};
    CLAY(CLAY_ID("paged-root"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        keyed_rows(screen_row);
        FOCAL_LAYER_MEMO(PAGE_ID, page_rows, &props,
                         .layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10)}});
    }
}

UTEST(ui_identity, a_suspended_subtree_gets_all_its_records_back)
{
    struct counter *page[PAGE_ROWS], *kept[PAGE_ROWS];
    unsigned int revision = 1;
    setup();
    ASSERT_TRUE(Focal_frame(ui, paged_screen, &revision, revision, 0));
    memcpy(page, page_row, sizeof page);
    memcpy(kept, screen_row, sizeof kept);
    const uint16_t layer = Focal_Layer_find(&tree, PAGE_ID.id);
    ASSERT_NE(FOCAL_LAYER_NONE, layer);
    Focal_suspendSubtree(ui, layer, 0x76543210u);
    unsigned int suspended = 0;
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i)
        suspended += ui->records[i] && ui->records[i]->suspended;
    EXPECT_EQ(PAGE_ROWS, suspended);
    Focal_resumeSubtree(ui, 0x76543210u);
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i)
        EXPECT_FALSE(ui->records[i] && ui->records[i]->suspended);
    ++revision;
    ASSERT_TRUE(Focal_frame(ui, paged_screen, &revision, revision, 16));
    for (unsigned int i = 0; i < PAGE_ROWS; ++i) {
        EXPECT_EQ(page[i], page_row[i]);
        EXPECT_EQ(kept[i], screen_row[i]);
        EXPECT_EQ(2u, page_row[i]->passes);
        EXPECT_EQ(2u, screen_row[i]->passes);
    }
    EXPECT_FALSE(Focal_error(ui));
}

UTEST(ui_identity, cleanup_registration_errors)
{
    int show = 1;
    ASSERT_TRUE(setup());
    reentrant_checks = reentrant_errors = 0;
    bad_pointer_errors = 0;
    bad_pointer_name = 0;

    ASSERT_TRUE(Focal_frame(ui, reentrant_page, &show, 1, 0));
    ASSERT_TRUE(!Focal_error(ui));
    show = 0;
    (void)Focal_frame(ui, reentrant_page, &show, 2, 16);
    ASSERT_EQ(reentrant_checks, 2u);
    ASSERT_EQ(reentrant_errors, 2u);
    ASSERT_TRUE(Focal_error(ui));
    ASSERT_TRUE(Focal_errorName(ui) &&
                !strcmp(Focal_errorName(ui), "Focal_onCleanup"));

    Focal_clearError(ui);
    (void)Focal_frame(ui, bad_pointer_page, 0, 3, 32);
    ASSERT_EQ(bad_pointer_errors, 1u);
    ASSERT_TRUE(bad_pointer_name && !strcmp(bad_pointer_name, "Focal_onCleanup"));

    free(clay_memory);
    clay_memory = 0;
    free(ui_storage);
    ui_storage = 0;
}

UTEST_MAIN();

/* Menu tree reads under seeded interleavings of the UI task, which reads a
 * page's rows, and the timer task, which publishes changes: the EXR II live
 * preview reports each setting stock applies (a new revision, the same
 * rows), and stock leaving a screen changes the page's rows.
 *
 * A read the tree changed under returns CHANGED. Two Focalized UI hangs on
 * the X-E2S took that for something else:
 *  - 423d8d4f6e8: a row read once, CHANGED, was taken for a missing row; the
 *    page dropped for a frame and its live picker remounted on stock's stale
 *    value. FM_Menu_readRowNow reads it again.
 *  - 9d2a36d01e1: a walk of the page's rows that ended early on CHANGED was
 *    committed as the page's rows; the focused row was not among them, and
 *    OK opened the wrong row. A walk is committed only when its revision is
 *    still current (Focalized_MenuRows_settle).
 * The timer task publishes at most once per 10 ms; reads take no time, so a
 * row read races at most one publication. */
#include "fake_providers.h"
#include "fm_mod_menu.h"
#include "fm_elapsed.h"
#include "fm_interleave.h"
#include "utest.h"

#include <stdio.h>
#include <string.h>

#define SEEDS 2000u
#define ACTIONS 400u
#define ROWS 6
#define PUBLISH_GAP_MS 10u

enum { ROOT = 100, PAGE, ROW_FIRST };
enum violation { NONE, ROW_MISSING, FOCUS_LOST };

static struct FM_FakeMenuProvider menu;
static struct FM_Interleave clock_;
static uint32_t last_publish;
static int in_read;

/* The timer task: publish a revision (the live preview), or change the
 * page's rows (stock leaving a screen hides or shows its last row). */
static void timer_task(void)
{
    if (FM_Elapsed_since(clock_.clock, last_publish) < PUBLISH_GAP_MS) return;
    last_publish = clock_.clock;
    if (FM_Interleave_chance(&clock_, 200u)) {
        FM_MenuId rows[ROWS];
        const int count = FM_Interleave_chance(&clock_, 500u) ? ROWS : ROWS - 1;
        for (int i = 0; i < count; ++i) rows[i] = ROW_FIRST + i;
        (void)FM_FakeMenuProvider_setChildren(&menu, &menu.nodes[1], rows, count);
    }
    FM_Menu_advanceRevision();
}

/* The timer task preempts the UI task inside a read. */
static void did_read(FM_MenuId id)
{
    (void)id;
    if (in_read || !FM_Interleave_chance(&clock_, 300u)) return;
    in_read = 1;
    timer_task();
    in_read = 0;
}

static void build_tree(void)
{
    FM_MenuId rows[ROWS];
    FM_FakeMenuProvider_init(&menu);
    menu.didRead = did_read;
    FM_FakeMenuProvider_add(&menu, ROOT, FM_MENU_NONE)->node.kind = FM_MenuKind_PAGE;
    FM_FakeMenuProvider_add(&menu, PAGE, ROOT)->node.kind = FM_MenuKind_PAGE;
    for (int i = 0; i < ROWS; ++i) {
        FM_FakeMenuProvider_add(&menu, ROW_FIRST + i, PAGE)->node.kind = FM_MenuKind_VALUE;
        rows[i] = ROW_FIRST + i;
    }
    (void)FM_FakeMenuProvider_setChildren(&menu, &menu.nodes[1], rows, ROWS);
    FM_ModMenu_publish();
}

/* Focalized_resolveNode before 423d8d4f6e8: one read. */
static enum FM_MenuRead read_once(FM_MenuId id, struct FM_MenuNode *out)
{
    return FM_Menu_readRow((struct FM_MenuRef){id, FM_Menu_revision()}, out);
}

/* The page's displayed rows, as Focalized_MenuRows_settle keeps them. */
struct rows { FM_MenuId ids[ROWS]; int count; FM_MenuId focused; };

static int has(const FM_MenuId *ids, int count, FM_MenuId id)
{
    for (int i = 0; i < count; ++i)
        if (ids[i] == id) return 1;
    return 0;
}

/* One walk of the page's rows, a row per read, committed by `commit_partial`
 * (before 9d2a36d01e1) or only when its revision is current. */
static void walk(struct rows *rows, int commit_partial)
{
    const FM_MenuRevision revision = FM_Menu_revision();
    FM_MenuId ids[ROWS];
    struct FM_MenuNode node;
    int count = 0;
    while (count < ROWS &&
           FM_Menu_readChild((struct FM_MenuRef){PAGE, revision}, count, &node) == FM_MenuRead_OK)
        ids[count++] = node.id;
    if (!commit_partial && !FM_Menu_isCurrent(revision)) return;
    memcpy(rows->ids, ids, sizeof ids);
    rows->count = count;
    if (!has(ids, count, rows->focused)) rows->focused = count ? ids[0] : FM_MENU_NONE;
}

static enum violation run(enum FM_MenuRead (*resolve)(FM_MenuId, struct FM_MenuNode *),
                          int commit_partial, char *detail, size_t size)
{
    for (uint32_t seed = 1; seed <= SEEDS; ++seed) {
        struct rows rows = {{0}, 0, ROW_FIRST + 3};
        build_tree();
        FM_Interleave_init(&clock_, seed, FM_Interleave_start(seed));
        last_publish = clock_.clock;
        for (unsigned int action = 0; action < ACTIONS; ++action) {
            struct FM_MenuNode node;
            (void)FM_Interleave_advance(&clock_, 8u);
            switch (FM_Interleave_below(&clock_, 3u)) {
            case 0:
                timer_task();
                break;
            case 1:
                /* The page exists in every revision. */
                if (resolve(PAGE, &node) != FM_MenuRead_OK) {
                    snprintf(detail, size, "seed %u: page read as missing", seed);
                    return ROW_MISSING;
                }
                break;
            default:
                walk(&rows, commit_partial);
                /* The focused row is the user's: while the tree still has
                 * it, the page keeps it focused. */
                if (rows.focused != ROW_FIRST + 3 &&
                    has(menu.nodes[1].children, menu.nodes[1].child_storage_count, ROW_FIRST + 3)) {
                    snprintf(detail, size, "seed %u: focus left row 3; the walk kept %d of %d rows",
                             seed, rows.count, menu.nodes[1].child_storage_count);
                    return FOCUS_LOST;
                }
                break;
            }
        }
    }
    return NONE;
}

UTEST(revision_interleave, reads_and_walks_keep_rows_and_focus)
{
    char detail[96] = "";
    const enum violation found = run(FM_Menu_readRowNow, 0, detail, sizeof detail);
    if (found) printf("%s\n", detail);
    ASSERT_EQ(NONE, found);
}

/* 423d8d4f6e8. */
UTEST(revision_interleave, one_read_takes_a_change_for_a_missing_row)
{
    char detail[96] = "";
    ASSERT_EQ(ROW_MISSING, run(read_once, 0, detail, sizeof detail));
    printf("found: before 423d8d4f6e8: %s\n", detail);
}

/* 9d2a36d01e1. */
UTEST(revision_interleave, a_partial_walk_loses_the_focused_row)
{
    char detail[96] = "";
    ASSERT_EQ(FOCUS_LOST, run(FM_Menu_readRowNow, 1, detail, sizeof detail));
    printf("found: before 9d2a36d01e1: %s\n", detail);
}

UTEST_MAIN();

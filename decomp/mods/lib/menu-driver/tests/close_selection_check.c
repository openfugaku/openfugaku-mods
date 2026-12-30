/* Real driver; stock cursor movement and lib/menu ownership are the boundary
 * fixtures. open_page keeps a private native row but presents a shared page. */
#include "x70mod.h"
#undef X70_SHARED
#define X70_SHARED
#include "../driver.c"
#include "utest.h"
#include <string.h>

static struct x70_menu_node root, other_root, native[3], logical[2];
static struct x70_menu_child children[5];
static struct x70_menu_item owners[3], pages[2];
static const struct x70_menu_item *row_owners[4];
static const struct x70_menu_node *cursor;
static unsigned int cursor_row, steps, rows;
static int statuses[4], stalled;
/* Stock's setting of the list: only a cursor key writes it. */
static int writes_values, setting_value;
static unsigned int keys_sent, setting_writes;
static void (*menu_posted)(void), (*overlay_posted)(void);

const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *parent,
                                            unsigned int raw)
{ return parent == &root && raw < rows ? row_owners[raw] : 0; }
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{
    if (item && item->open_page) item = item->open_page;
    if (item == &pages[0]) return &logical[0];
    if (item == &pages[1]) return &logical[1];
    return 0;
}
const struct x70_menu_node *x70_menu_driver_body_node(void) { return cursor; }
unsigned int x70_menu_driver_body_row(void) { return cursor_row; }
int x70_menu_driver_body_row_status(unsigned int raw) { return statuses[raw]; }
int x70_menu_driver_body_active(void) { return 1; }
unsigned int x70_menu_driver_body_depth(void) { return 2; }
int x70_menu_driver_body_step(const struct x70_menu_node *node)
{
    unsigned int tried;
    ++steps;
    if (stalled) return 1;
    for (tried = 0; tried < rows; ++tried) {
        cursor_row = (cursor_row + 1) % rows;
        if (statuses[cursor_row] >= 0 && statuses[cursor_row] < 2) break;
    }
    return node == cursor;
}
unsigned int x70_menu_driver_body_key(enum x70_menu_driver_key key) { return key + 1; }
int x70_menu_driver_body_key_writes(const struct x70_menu_node *node, unsigned int row)
{ return writes_values; }
int x70_menu_driver_body_send(unsigned int code, int release)
{
    if (code == X70_MENU_DRIVER_DOWN + 1u && !release) ++keys_sent;
    return 0;
}
int x70_menu_driver_body_ready(void) { return 1; }
void x70_menu_driver_body_yield(void) {}
int x70_menu_post(void (*callback)(void)) { menu_posted = callback; return 0; }
int x70_screen_overlay_post(void (*callback)(void)) { overlay_posted = callback; return 0; }

/* Stock processes the DOWN key: it moves and writes the row's value. */
static void process_key(void)
{
    (void)x70_menu_driver_body_step(cursor);
    setting_value = children[cursor_row].key;
    ++setting_writes;
    menu_posted();
    overlay_posted();
}
static int open_row(unsigned int key, unsigned int activated)
{
    const struct x70_menu_driver_target target = {.parent = &root, .key = key};
    return activated ? x70_menu_driver_open_activated(&target) : x70_menu_driver_open(&target);
}

static void reset(void)
{
    memset(&root, 0, sizeof root);
    memset(owners, 0, sizeof owners);
    memset(row_owners, 0, sizeof row_owners);
    memset(statuses, 0, sizeof statuses);
    root.children_18 = children;
    rows = 3;
    for (unsigned int i = 0; i < rows; ++i)
        children[i] = (struct x70_menu_child){(int)(10 + i), &native[i]};
    children[rows] = (struct x70_menu_child){X70_MENU_CHILD_END_KEY, 0};
    owners[0].open_page = &pages[0];
    owners[1].open_page = &pages[1];
    cursor = &root;
    cursor_row = steps = stalled = 0;
    writes_values = keys_sent = setting_writes = 0;
    setting_value = -1;
    x70_menu_driver_reset();
}

UTEST(close_selection, shared_page_resolves_private_native_descriptor)
{
    reset();
    row_owners[1] = &owners[0];
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &logical[0]), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 1u);
    ASSERT_EQ(steps, 1u);
}

UTEST(close_selection, duplicate_keys_keep_child_and_owner_identity)
{
    reset();
    children[0].key = children[1].key;
    row_owners[0] = &owners[1];
    row_owners[1] = &owners[0];
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &logical[0]), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 1u);
    cursor_row = steps = 0;
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &native[1]), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 1u);
}

UTEST(close_selection, unrelated_same_key_is_absent_without_dispatch)
{
    reset();
    row_owners[1] = &owners[1];
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &logical[0]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, ambiguous_shared_page_fails_without_dispatch)
{
    reset();
    children[0].key = children[1].key;
    row_owners[0] = row_owners[1] = &owners[0];
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &logical[0]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, repeated_exact_occurrence_is_ambiguous)
{
    reset();
    children[0] = children[1];
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &native[1]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, hidden_disabled_and_invalid_statuses_fail_without_dispatch)
{
    for (int status = -1; status <= 4; ++status) {
        if (status == 0 || status == 1) continue;
        reset();
        statuses[1] = status;
        ASSERT_EQ(FM_menuDriverSelect(&root, 11, &native[1]), X70_MENU_DRIVER_FAILED);
        ASSERT_EQ(steps, 0u);
    }
}

UTEST(close_selection, hidden_opener_does_not_resolve)
{
    reset();
    row_owners[1] = &owners[0];
    statuses[1] = 3;
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &logical[0]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, ordinary_selection_and_restore_stay_unchanged)
{
    unsigned int row = 0;
    reset();
    ASSERT_EQ(FM_menuDriverSelect(&root, 12, &native[2]), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 2u);
    ASSERT_EQ(x70_menu_driver_restore(&root, &row), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 0u);
    steps = 0;
    statuses[0] = 1;
    ASSERT_EQ(FM_menuDriverSelect(&root, 10, &native[0]), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, null_child_option_is_an_exact_identity)
{
    reset();
    children[1].node = 0;
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, 0), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 1u);
}

UTEST(close_selection, wrong_parent_and_empty_table_fail_without_dispatch)
{
    reset();
    ASSERT_EQ(FM_menuDriverSelect(&other_root, 11, &native[1]), X70_MENU_DRIVER_FAILED);
    root.children_18 = 0;
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &native[1]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, owner_without_open_page_cannot_substitute_child)
{
    reset();
    row_owners[1] = &owners[0];
    owners[0].open_page = 0;
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &logical[0]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, stalled_cursor_stops_after_one_table_traversal)
{
    reset();
    stalled = 1;
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &native[1]), X70_MENU_DRIVER_FAILED);
    ASSERT_LE(steps, rows);
}

UTEST(close_selection, absent_key_and_terminated_empty_table_do_not_dispatch)
{
    reset();
    ASSERT_EQ(FM_menuDriverSelect(&root, 99, &native[1]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
    children[0] = (struct x70_menu_child){X70_MENU_CHILD_END_KEY, 0};
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &native[1]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

UTEST(close_selection, two_owners_presenting_same_page_are_ambiguous)
{
    reset();
    children[0].key = children[1].key;
    row_owners[0] = &owners[0];
    row_owners[1] = &owners[2];
    owners[2].open_page = &pages[0];
    ASSERT_EQ(FM_menuDriverSelect(&root, 11, &logical[0]), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(steps, 0u);
}

static void reset_options(void)
{
    reset();
    for (unsigned int i = 0; i < rows; ++i) children[i].node = 0;
    writes_values = 1;
}

UTEST(activated_row, one_key_writes_only_the_chosen_value)
{
    unsigned int from, to;
    for (from = 0; from < 3; ++from)
        for (to = 0; to < 3; ++to) {
            reset_options();
            cursor_row = from;
            ASSERT_EQ(open_row(10 + to, 1), X70_MENU_DRIVER_WAITING);
            ASSERT_EQ(keys_sent, 1u);
            ASSERT_EQ(open_row(10 + to, 1), X70_MENU_DRIVER_WAITING);
            process_key();
            ASSERT_EQ(open_row(10 + to, 1), X70_MENU_DRIVER_DONE);
            ASSERT_EQ(cursor_row, to);
            ASSERT_EQ(setting_value, (int)(10 + to));
            ASSERT_EQ(setting_writes, 1u);
            ASSERT_EQ(keys_sent, 1u);
        }
}

UTEST(activated_row, disabled_neighbor_is_passed_over)
{
    reset_options();
    statuses[1] = 2;
    ASSERT_EQ(open_row(12, 1), X70_MENU_DRIVER_WAITING);
    ASSERT_EQ(cursor_row, 0u);
    process_key();
    ASSERT_EQ(open_row(12, 1), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(setting_value, 12);
}

UTEST(activated_row, only_selectable_row_needs_no_key)
{
    reset_options();
    statuses[1] = statuses[2] = 2;
    ASSERT_EQ(open_row(10, 1), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(keys_sent, 0u);
}

UTEST(activated_row, unwritten_list_and_unactivated_row_move_the_cursor_only)
{
    reset_options();
    writes_values = 0;
    ASSERT_EQ(open_row(12, 1), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 2u);
    ASSERT_EQ(keys_sent, 0u);
    reset_options();
    ASSERT_EQ(open_row(12, 0), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(cursor_row, 2u);
    ASSERT_EQ(keys_sent, 0u);
}

UTEST(activated_row, unusable_row_sends_no_key)
{
    reset_options();
    statuses[1] = 2;
    ASSERT_EQ(open_row(11, 1), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(open_row(99, 1), X70_MENU_DRIVER_FAILED);
    children[2].key = 10;
    ASSERT_EQ(open_row(10, 1), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(keys_sent, 0u);
}

UTEST(activated_row, key_that_leaves_the_cursor_fails_once)
{
    reset_options();
    ASSERT_EQ(open_row(12, 1), X70_MENU_DRIVER_WAITING);
    menu_posted();
    overlay_posted();
    ASSERT_EQ(open_row(12, 1), X70_MENU_DRIVER_FAILED);
    ASSERT_EQ(keys_sent, 1u);
}

UTEST(activated_row, reset_forgets_the_awaited_row)
{
    reset_options();
    ASSERT_EQ(open_row(12, 1), X70_MENU_DRIVER_WAITING);
    x70_menu_driver_reset();
    ASSERT_EQ(open_row(11, 1), X70_MENU_DRIVER_WAITING);
    ASSERT_EQ(keys_sent, 2u);
    process_key();
    ASSERT_EQ(open_row(11, 1), X70_MENU_DRIVER_DONE);
    ASSERT_EQ(setting_value, 11);
}

UTEST_MAIN()

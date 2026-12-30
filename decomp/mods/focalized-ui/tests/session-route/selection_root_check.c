/* The stock root above the app's selection: SHOOTING, SET-UP or PLAYBACK,
 * found within the session's depth. It is walked at each read, because
 * lib/menu re-parents a shared page's node to stock's cursor as stock opens
 * it: a root kept from when the app told its selection would go stale
 * (focus/screens on the X-E2 4.11 drew FUNCTION (Fn) SETTING with SET-UP's
 * root accent when it was kept). */
#define X70MOD_H
#include "fm_mod_declarations.h"
#include "../../session_root_x70_110.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct x70_menu_node ui_setup_menu_node, ui_shooting_menu_node;
static struct Focalized_MenuItem selected;
static int has_selection;

const struct Focalized_MenuItem *Focalized_sessionSelection(unsigned int *tab_rail)
{
    *tab_rail = 0;
    return has_selection ? &selected : 0;
}
const struct x70_menu_node *x70_menu_driver_switching_root(void) { return 0; }
void x70_menu_driver_reset(void) {}
int x70_menu_driver_switch_root(const struct x70_menu_node *root) { (void)root; return 0; }
int x70_menu_driver_switch_step(void) { return X70_MENU_DRIVER_DONE; }

int main(void)
{
    struct x70_menu_node chain[SESSION_MAX_DEPTH + 1], page = {0}, row = {0};
    struct Focalized_NativeParent parents[1];
    unsigned int i;

    assert(Focalized_topRoot(&ui_setup_menu_node) && Focalized_topRoot(&ui_shooting_menu_node));
    assert(Focalized_topRoot(FOCALIZED_X70_PLAYBACK_ROOT) && !Focalized_topRoot(&page));
    assert(!Focalized_topRoot(0) && !Focalized_rootAbove(0));

    /* No selection has no root. */
    assert(!Focalized_sessionStockSelectionRoot());

    /* A row two pages below SET-UP. */
    page.parent_14 = &ui_setup_menu_node;
    row.parent_14 = &page;
    selected.stock_parent = &row;
    has_selection = 1;
    assert(Focalized_sessionStockSelectionRoot() == &ui_setup_menu_node);

    /* Stock opens the shared page from SHOOTING: lib/menu re-parents its
     * node, and the selection's root follows without the app telling its
     * selection again. */
    page.parent_14 = &ui_shooting_menu_node;
    assert(Focalized_sessionStockSelectionRoot() == &ui_shooting_menu_node);

    /* A shared page's row walks from its first native parent, here the
     * PLAYBACK root, not from the shared page's own parent. */
    parents[0] = (struct Focalized_NativeParent){FOCALIZED_X70_PLAYBACK_ROOT, &row, 1};
    selected.native_parents = parents;
    selected.native_parent_count = 1;
    assert(Focalized_sessionStockSelectionRoot() == FOCALIZED_X70_PLAYBACK_ROOT);

    /* A row under no top root has no root. */
    page.parent_14 = 0;
    selected.native_parents = 0;
    selected.native_parent_count = 0;
    assert(!Focalized_sessionStockSelectionRoot());

    /* A root SESSION_MAX_DEPTH steps up or more is not found. */
    memset(chain, 0, sizeof chain);
    for (i = 0; i < SESSION_MAX_DEPTH; ++i) chain[i].parent_14 = &chain[i + 1];
    chain[SESSION_MAX_DEPTH].parent_14 = &ui_setup_menu_node;
    assert(!Focalized_rootAbove(&chain[1]));
    assert(Focalized_rootAbove(&chain[2]) == &ui_setup_menu_node);

    puts("selection root: ok");
    return 0;
}

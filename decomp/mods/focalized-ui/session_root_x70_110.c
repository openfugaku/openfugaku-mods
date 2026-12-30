/* Stock's menu roots: the top roots stock's mode follows, the root above the
 * app's selection, and native root navigation through lib/menu-driver. The
 * stock flow owns its cursor context and consumes ROOT_READY after this
 * adapter completes. */
#include "session_stock_internal.h"
#include "session_internal.h"
#include "menu_structure_x70_110.h"
#include "x70_menu_driver.h"

extern struct x70_menu_node ui_setup_menu_node, ui_shooting_menu_node;

int Focalized_topRoot(const struct x70_menu_node *node)
{
    return node == &ui_setup_menu_node || node == &ui_shooting_menu_node ||
        node == FOCALIZED_X70_PLAYBACK_ROOT;
}

const struct x70_menu_node *Focalized_rootAbove(const struct x70_menu_node *node)
{
    unsigned int depth;
    for (depth = 0; node && depth < SESSION_MAX_DEPTH; ++depth, node = node->parent_14)
        if (Focalized_topRoot(node)) return node;
    return 0;
}

/* Walked at each read, not kept from when the app told its selection:
 * lib/menu re-parents a shared page's node to stock's cursor as stock opens
 * it (x70_menu_internal_prepare_open), so a root found earlier goes stale. */
const struct x70_menu_node *Focalized_sessionStockSelectionRoot(void)
{
    unsigned int tab_rail;
    const struct Focalized_MenuItem *item = Focalized_sessionSelection(&tab_rail);
    return !item ? 0 : Focalized_rootAbove(item->native_parent_count ?
        item->native_parents[0].parent : item->stock_parent);
}

void Focalized_sessionRootClear(void)
{
    if (x70_menu_driver_switching_root()) x70_menu_driver_reset();
}

int Focalized_sessionRootRequest(const struct x70_menu_node *root)
{
    Focalized_sessionRootClear();
    return root && !x70_menu_driver_switch_root(root);
}

enum Focalized_StockStatus Focalized_sessionRootStep(void)
{
    switch (x70_menu_driver_switch_step()) {
    case X70_MENU_DRIVER_DONE:
        return FOCALIZED_STOCK_ROOT_READY;
    case X70_MENU_DRIVER_WAITING:
        return FOCALIZED_STOCK_WAITING;
    default:
        return FOCALIZED_STOCK_FAILED;
    }
}

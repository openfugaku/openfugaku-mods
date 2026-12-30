#include "menu_structure_x70_110.h"
#include "api.h"
#include "fujimod_actions.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "x70_vectors.h"
#include "../lib/menu/include/x70_menu.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include <stddef.h>
#include <string.h>

/* The Q app's menu model: it reads option availability and icons through
 * this source. The tree menu reads rows and actions through FM_Menu_* and
 * FM_Action_*, so nothing else of the stock-typed row source is here. */

/* The row's item from the stock choice action embedded in it. */
static const struct Focalized_MenuItem *Focalized_stockChoiceItem(
    const struct fujimod_action *action)
{
    return (const struct Focalized_MenuItem *)((const unsigned char *)action -
        offsetof(struct Focalized_MenuItem, stock_action));
}

static const struct x70_menu_node *Focalized_stockChoiceNode(const struct Focalized_MenuItem *item)
{ return item->commits_choice ? item->stock_parent : item->stock_node; }

static unsigned int Focalized_menuOptionIcon(void *context, const struct Focalized_MenuItem *item,
                                           unsigned int key)
{
    int raw;
    const struct x70_menu_record *record;
    (void)context;
    if (!item || !item->choice) return 0;
    /* A declaration's option.menu.icon (lib/menu ARTWORK.md). */
    if (item->choice == &item->menu_action) return action_artwork(item->choice, key);
    if (item->choice != &item->stock_action) return 0;
    /* A stock popup draws its record's caption resource with any icon that
     * resource carries. */
    const struct x70_menu_node *node = Focalized_stockChoiceNode(item);
    raw = x70_menu_node_option_shown(node, key);
    if (raw < 0) return 0;
    record = &node->records_1c[raw];
    return Focalized_x70Artwork((unsigned int)(record->word[1] ? record->word[1] : record->word[0]));
}

static int Focalized_menuKeyEnabled(const struct x70_menu_node *node, unsigned int key)
{
    int status = x70_menu_node_key_status(node, key);
    return status < 0 ? -1 : status < 2;
}

static int Focalized_menuOptionStatus(void *context, const struct Focalized_MenuItem *item,
                                    unsigned int key)
{
    const struct x70_menu_node *nodes[2];
    unsigned int index, setting;
    int enabled;

    (void)context;
    if (!item) return -1;
    nodes[0] = Focalized_stockChoiceNode(item);
    nodes[1] = item->menu_item ? item->menu_item->parent : 0;
    for (index = 0; index < sizeof nodes / sizeof nodes[0]; ++index) {
        if (!nodes[index] || (index && nodes[index] == nodes[0])) continue;
        enabled = Focalized_menuKeyEnabled(nodes[index], key);
        if (enabled >= 0) return enabled;
    }
    setting = item->menu_item ? x70_menu_item_setting(item->menu_item) : 0;
    if (!setting && item->stock_node)
        setting = x70_menu_node_setting(item->stock_node);
    return setting ? ui_setting_availability(setting, key) < 2 : -1;
}

/* ---- Row artwork ---------------------------------------------------- */

/* A stock bitmap a row of the presented page draws, or one of its choices
 * (PIN TO's C1 to C7). */
static int page_artwork(unsigned int id)
{
    const struct x70_menu_item *opener = x70_menu_page_opener();
    const struct x70_menu_item *page = opener && opener->open_page ? opener->open_page : opener;
    const struct x70_menu_node *node = page ? x70_menu_item_node(page) : 0;
    struct x70_menu_row row;
    for (unsigned int index = 0; node && !x70_menu_node_row(node, index, &row); ++index) {
        if (row.icon && Focalized_x70Artwork(row.icon) == id) return 1;
        for (unsigned int choice = 0; row.item && choice < x70_menu_choice_capacity(row.item);
             ++choice)
            if (Focalized_x70Artwork(x70_menu_choice_bitmap(row.item, choice)) == id) return 1;
    }
    return 0;
}

static const struct Focalized_MenuSource menu_source = {
    .option_status = Focalized_menuOptionStatus, .option_icon = Focalized_menuOptionIcon,
};

int Focalized_menuOpenEmpty(struct Focalized_MenuModel *out)
{
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    out->source = &menu_source;
    out->tab_count = 1;
    return 0;
}

/* Commit choice `key` of the stock choice table `node` as stock's menu does
 * (qfn_stock_menu_apply). Not inlined: walkthroughs observe its entry as the
 * native commit. */
void Focalized_menuCommitStockChoice(const struct x70_menu_node *node,
                                    const struct qfn_stock_action *setting,
                                    unsigned int key)
{
    (void)node;
    /* Stock applies a committed key even when it matches the current choice;
     * IMAGE QUALITY's setter also writes the combined profile value then. */
    qfn_stock_menu_apply(setting, key);
}

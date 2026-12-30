#include "resources.h"
/* EDIT/SAVE QUICK MENU's stock descriptors and presentation resources. */
#include "menu_structure_x70_110.h"
#include "menu_rows.h"
#include "rows_x70_110.h"
#include "Grid.h"
#include "x70_stock_menu.h"
#include "../lib/menu/include/x70_menu_types.h"
#include "x70_action_resources.h"
#include "x70_bitmaps.h"
#include "x70_qfn.h"
#include "x70_qfn_native.h"
#include "q_menu.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include <string.h>

static const struct x70_menu_record *assignment_record(
    const struct Focalized_MenuItem *item, unsigned int key)
{
    const struct x70_menu_node *node = item->stock_node;
    const struct x70_menu_child *child;
    const struct x70_menu_record *record;
    unsigned int raw = 0;
    while (x70_menu_child_next(node, &raw, &child, &record))
        if ((unsigned int)child->key == key) return record;
    return 0;
}

static void assignment_row(const struct Focalized_MenuItem *item, unsigned int key,
                             struct Focal_Row *row)
{
    const struct x70_menu_record *record = assignment_record(item, key);
    if (!record) return;
    const struct x70_qfn_binding *binding = x70_qfn_native_q_assignment_binding(
        x70_menu_node_setting(item->stock_node), key);
    /* Only stock caption IDs carry a title in word 0. Registered rows put
     * artwork there, including declaration-backed GVFFs, and text in word 1.
     * Resolve replaced stock operations through their enrolled declaration. */
    unsigned int label = binding ? binding->label :
        record->word[0] && record->word[0] <= FOCALIZED_ENCODING_CAPTION_LAST ? record->word[0] : record->word[1];
    Focalized_menuTextSet(&row->label, x70_action_resource_caption(label, 1));
    if (!row->label.utf8[0])
        Focalized_menuTextSet(&row->label, x70_action_resource_caption(record->word[1], 1));
    int icon_only = !row->label.utf8[0];
    if (!row->label.utf8[0])
        Focalized_menuTextSet(&row->label, x70_action_resource_caption(record->word[1], 0));
    /* The compact caption's leading glyph is the native function icon.
     * Otherwise use the editor's word-4 artwork (0x01a06de8), never the
     * generic Q prefix from its title. */
    unsigned int artwork = binding && binding->menu_icon ? binding->menu_icon :
        x70_action_resource_artwork(record->word[1]);
    if (!artwork || artwork == FOCALIZED_BADGE_GLYPH_QUICK_MENU)
        artwork = x70_bitmap_resource(record->word[4]) ? record->word[4] :
            x70_action_resource_artwork(record->word[4] ? record->word[4] : record->word[0]);
    if (artwork == FOCALIZED_BADGE_GLYPH_QUICK_MENU) artwork = 0;
    /* The stock Kelvin assignment is an icon-only caption. Use the same
     * translated function name as the native white balance picker. */
    if (icon_only && artwork == FOCALIZED_BADGE_GLYPH_COLOR_TEMPERATURE)
        Focalized_menuTextSet(&row->label, x70_action_resource_caption(FOCALIZED_RESOURCE_COLOR_TEMPERATURE, 0));
    if (x70_bitmap_resource(artwork)) {
        row->icon_role = 0;
        row->icon_glyph = 0;
        row->icon_vector = artwork;
        return;
    }
    struct Focalized_MenuItem icon_item = {.label_text = "", .icon_resource = artwork};
    struct Focal_Row icon = {0};
    Focalized_menuRowLabel(&icon, &icon_item);
    row->icon_role = icon.icon_role;
    row->icon_glyph = icon.icon_glyph;
    row->icon_vector = icon.icon_vector;
}

int Focalized_qSlotChoices(unsigned int tile, struct qfn_stock_action *out)
{
    const struct x70_menu_node *node = tile < X70_QFN_TILES ? x70_qfn_native_q_slot(tile) : 0;
    if (!node) return 0;
    *out = (struct qfn_stock_action){.setting = x70_menu_node_setting(node),
        .count = x70_qfn_native_choice_count(node), .current = qfn_stock_current,
        .apply = qfn_stock_apply, .popup_children = node->children_18,
        .popup_records = node->records_1c};
    return 1;
}

/* The function tile `tile` holds, or ACTION_VALUE_NONE. */
static unsigned int tile_function(unsigned int tile)
{
    struct qfn_stock_action choices;
    return Focalized_qSlotChoices(tile, &choices) ? qfn_stock_selected(&choices) :
        ACTION_VALUE_NONE;
}

static void quick_slot(const struct Focalized_MenuItem *item, struct Focal_Row *row)
{
    memset(row, 0, sizeof *row);
    assignment_row(item, tile_function(item->key), row);
    row->disabled = item->disabled;
    row->opens = 1;
}

/* The first tile, other than the item's own, whose assignment is `key`. */
static int assignment_holder(const struct Focalized_MenuItem *item, unsigned int key)
{
    for (unsigned int tile = 0; tile < X70_QFN_TILES; ++tile)
        if (tile != item->key && tile_function(tile) == key) return (int)tile;
    return -1;
}

const struct Focal_FooterHint Focalized_qSlotHints_x70_110[2] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SET_CANCEL_HINTS},
    {FOCAL_FOOTER_GLYPH_CANCEL, FOCALIZED_RESOURCE_SET_CANCEL_HINTS}};

static const struct Focal_Grid quick_grid = {
    FOCAL_QUICK_MENU_GRID_LAYOUT, .title_glyph = FOCALIZED_BADGE_GLYPH_QUICK_MENU,
    .read = quick_slot, .option = assignment_row,
    .coordinates = 1, .holder = assignment_holder,
};

const struct Focal_Grid *Focalized_menuGrid_x70_110(const struct x70_menu_node *node)
{
    return node == (const struct x70_menu_node *)ui_qfn_slot_picker_node ? &quick_grid : 0;
}

int Focalized_qSlot(unsigned int tile, struct Focalized_MenuItem *out)
{
    const struct x70_menu_node *node = tile < X70_QFN_TILES ? x70_qfn_native_q_slot(tile) : 0;
    if (!node) return 0;
    *out = (struct Focalized_MenuItem){.kind = FOCAL_ITEM_CHOICE, .index = (unsigned short)tile,
        .stock_node = node, .key = tile, .grid = &quick_grid,
        .footer_hints = Focalized_qSlotHints_x70_110, .footer_hint_count = 2};
    return 1;
}

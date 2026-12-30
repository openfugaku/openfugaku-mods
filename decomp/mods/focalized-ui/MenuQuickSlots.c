/* EDIT/SAVE QUICK MENU: stock's page of sixteen assignment slots. The page's
 * view places the slots in the four-column grid the Q app drew; each slot is
 * a value whose action lists the functions it can hold. */
#include "MenuQuickSlots.h"

#include "Grid.h"
#include "assets.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "menu_model.h"
#include "menu_rows.h"
#include "menu_structure_x70_110.h"
#include "q_menu.h"
#include "x70_qfn.h"
#include "x70_qfn_native.h"
#include "x70_menu_rows.h"
#include "x70_stock_menu.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include <string.h>

/* The grid the Q app drew its assignment tiles in. */
static const struct Focal_Grid Focalized_quickMenuLayout = {
    FOCAL_QUICK_MENU_GRID_LAYOUT};

/* Copy as much of `text` as fits, ending on a whole character. */
static void Focalized_quickMenuText(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    memset(out, 0, sizeof *out);
    if (!text) return;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    memcpy(out->utf8, text, length);
    out->utf8[length] = 0;
}

/* The assignment row's icon in the form an action option or a node carries. */
static void Focalized_quickMenuIcon(struct FM_Icon *out, const struct Focal_Row *row)
{
    struct Focal_ResolvedAsset asset = {0};
    out->kind = FM_IconKind_NONE;
    out->value = 0;
    if (Focalized_x70AssetResolve(row->icon_role, &asset)) {
        out->kind = asset.kind == FOCAL_ASSET_KIND_GLYPH ? FM_IconKind_GLYPH :
            FM_IconKind_ARTWORK;
        out->value = asset.id;
    } else if (row->icon_vector) {
        out->kind = FM_IconKind_ARTWORK;
        out->value = row->icon_vector;
    } else if (row->icon_glyph) {
        out->kind = FM_IconKind_GLYPH;
        out->value = row->icon_glyph;
    }
}

int Focalized_MenuQuickSlots_page(const struct x70_menu_node *node)
{
    return node && node == (const struct x70_menu_node *)ui_qfn_slot_picker_node;
}

int Focalized_MenuQuickSlots_slot(const struct x70_menu_row *row)
{
    return row && row->raw < X70_QFN_TILES &&
        row->parent == (const struct x70_menu_node *)ui_qfn_slot_picker_node;
}

unsigned int Focalized_MenuQuickSlots_columns(void)
{
    return Focalized_quickMenuLayout.columns;
}

/* The Q app reads a tile's function and artwork from the assignment row of
 * the key it holds; the tree describes the same key as the slot's value. */
void Focalized_MenuQuickSlots_node(const struct x70_menu_row *row,
                                   struct FM_MenuNode *node)
{
    struct Focalized_MenuItem slot;
    struct Focal_Row value = {0};
    if (!Focalized_qSlot(row->raw, &slot)) return;
    slot.grid->read(&slot, &value);
    Focalized_quickMenuText(&node->label, value.label.utf8);
    Focalized_quickMenuIcon(&node->icon, &value);
    node->kind = FM_MenuKind_VALUE;
    node->action = FM_Id_make(FM_ACTION_quick_menu_slot, (uint16_t)(row->raw + 1u));
    node->item_view = FM_VIEW_MenuQuickSlotTile;
    node->detail_view = 0;
}

/* One slot: the tile the Q app drew, showing the function's artwork. */
static void MenuQuickSlotTile(const struct FM_MenuView *view)
{
    const unsigned int item = FM_Id_item(view->id);
    struct Focalized_MenuItem slot;
    struct Focal_Row value = {0};
    struct Focal_ResolvedAsset asset = {0};
    unsigned int artwork;
    if (!item || item > X70_QFN_TILES || !Focalized_qSlot(item - 1u, &slot)) return;
    slot.grid->read(&slot, &value);
    (void)Focalized_x70AssetResolve(value.icon_role, &asset);
    artwork = asset.id ? asset.id : value.icon_vector ? value.icon_vector :
        value.icon_glyph;
    FOCAL_GRID_TILE(.grid = slot.grid, .index = item - 1u, .artwork = artwork,
                    .focused = view->focused);
}
FM_MENU_VIEW(MenuQuickSlotTile);

/* The page: rows of four slots, as the Q app laid its tiles out. */
static void MenuQuickSlots(const struct FM_MenuView *view)
{
    const struct Focal_Grid *layout = &Focalized_quickMenuLayout;
    const unsigned int columns = layout->columns;
    unsigned int first;
    if (!columns) return;
    FM_Menu_columns(columns);
    CLAY(FOCAL_ID("quick-grid"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .padding = {layout->inset_left, 0, layout->inset_top, 0},
                   .childGap = layout->row_gap,
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
    }) {
        for (first = 0; first < (unsigned int)view->node->child_count; first += columns) {
            unsigned int at;
            CLAY(FOCAL_IDI("quick-row", first / columns), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                           .childGap = layout->column_gap,
                           .layoutDirection = CLAY_LEFT_TO_RIGHT},
            }) {
                for (at = first; at < first + columns &&
                     at < (unsigned int)view->node->child_count; ++at)
                    FM_Menu_slot(FM_Menu_getChildId(view->id, (int)at));
            }
        }
    }
}
FM_MENU_VIEW(MenuQuickSlots);

/* A slot's action: the functions its tile can hold. The item is the tile's
 * handle, one past its place. */
static int Focalized_quickMenuChoices(uint32_t item, struct qfn_stock_action *out)
{
    return item && item <= X70_QFN_TILES &&
        Focalized_qSlotChoices((unsigned int)item - 1u, out);
}

static int Focalized_quickMenuSlotCount(uint32_t item)
{
    struct qfn_stock_action choices;
    return Focalized_quickMenuChoices(item, &choices) ? (int)qfn_stock_count(&choices) : 0;
}

static void Focalized_quickMenuSlotOption(uint32_t item, int index,
                                          struct FM_ActionOption *out)
{
    struct qfn_stock_action choices;
    struct Focalized_MenuItem slot;
    struct Focal_Row value = {0};
    unsigned int key;
    if (index < 0 || !Focalized_quickMenuChoices(item, &choices)) return;
    key = qfn_stock_key(&choices, (unsigned int)index);
    out->key = key;
    out->allowed = qfn_stock_allowed(&choices, key) != 0;
    if (!Focalized_qSlot((unsigned int)item - 1u, &slot)) return;
    slot.grid->option(&slot, key, &value);
    Focalized_quickMenuText(&out->caption, value.label.utf8);
    Focalized_quickMenuIcon(&out->artwork, &value);
}

/* The option the camera holds for the slot, by its key. */
static int Focalized_quickMenuSlotValue(uint32_t item)
{
    struct qfn_stock_action choices;
    const unsigned int current = Focalized_quickMenuChoices(item, &choices) ?
        qfn_stock_selected(&choices) : ACTION_VALUE_NONE;
    return current == ACTION_VALUE_NONE ? -1 : (int)current;
}

static enum FM_Result Focalized_quickMenuSlotWrite(uint32_t item, int value)
{
    struct qfn_stock_action choices;
    if (value < 0 || !Focalized_quickMenuChoices(item, &choices) ||
        !qfn_stock_allowed(&choices, (unsigned int)value))
        return FM_Result_REJECTED;
    qfn_stock_commit(&choices, (unsigned int)value);
    return FM_Result_DONE;
}

FM_ACTION(quick_menu_slot,
    .read = Focalized_quickMenuSlotValue,
    .write = Focalized_quickMenuSlotWrite,
    .count = Focalized_quickMenuSlotCount,
    .option = Focalized_quickMenuSlotOption);

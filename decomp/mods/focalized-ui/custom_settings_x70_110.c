/* Which menu rows custom settings carry, and the selected custom setting,
 * for the menu to mark. CUSTOM SETTINGS (recipes) and the owners of the
 * settings are optional: without them nothing is marked. */
#include "custom_settings_x70_110.h"
#include "../lib/menu/include/x70_menu.h"
#include "x70_menu_rows.h"
#include "../lib/custom-settings/include/fm_custom_setting.h"
#include "fm_projection.h"
#include "fm_stock_menu_native.h"
#include <string.h>

extern const void *FM_CustomSettings_row(unsigned int value) __attribute__((weak));
extern int recipes_carries_setting(unsigned int setting) __attribute__((weak));
extern unsigned int recipes_current_mark(unsigned int *icon) __attribute__((weak));

int Focalized_rowCustom_x70_110(const struct x70_menu_row *row)
{
    unsigned int value;
    if (!recipes_carries_setting) return 0;
    if (row->setting && recipes_carries_setting(row->setting)) return 1;
    if (!FM_CustomSettings_row) return 0;
    /* An enrolled row, or a page above one. A row of a stock list names its
     * declaration only by the node it opens. */
    for (value = 0; value < FM_CUSTOM_VALUES; ++value) {
        const struct x70_menu_item *carried = FM_CustomSettings_row(value);
        for (; carried; carried = carried->parent_item) {
            const struct x70_menu_node *node = x70_menu_item_node(carried);
            if (carried == row->item || (node && (node == row->node || node == row->child))) return 1;
        }
    }
    return 0;
}

int Focalized_treeRowCustom_x70_110(unsigned int id)
{
    const struct x70_menu_node *parent;
    const struct x70_menu_item *record;
    struct x70_menu_row row;
    unsigned int raw;
    if (!recipes_carries_setting) return 0;
    if (FM_StockMenu_nativeRow((FM_MenuId)id, &parent, &raw))
        return x70_menu_node_raw_row(parent, raw, &row) >= 0 && Focalized_rowCustom_x70_110(&row);
    record = FM_Projection_record((FM_MenuId)id);
    if (!record) return 0;
    memset(&row, 0, sizeof row);
    row.item = record;
    row.node = row.child = x70_menu_item_node(record);
    return Focalized_rowCustom_x70_110(&row);
}

unsigned int Focalized_customBadge_x70_110(unsigned int *glyph)
{
    *glyph = 0;
    return recipes_current_mark ? recipes_current_mark(glyph) : 0;
}

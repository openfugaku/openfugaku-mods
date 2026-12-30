/* The editor each stock row opens, from the row's declaration
 * (rows_x70_110.c). */
#include "menu_editor.h"

#include "direct_actions.h"
#include "fm_stock_menu_native.h"
#include "rows_x70_110.h"
#include "x70_menu_rows.h"

extern struct x70_menu_node ui_setup_menu_node;

const struct Focal_Editor *Focalized_menuEditor(FM_MenuId row)
{
    const struct x70_menu_node *parent = 0;
    unsigned int raw;
    const struct Focalized_RowDeclaration *declaration;
    if (!FM_StockMenu_nativeRow(row, &parent, &raw) || !parent || !parent->children_18)
        return 0;
    declaration = Focalized_RowDeclaration_x70_110(parent,
        parent->children_18[raw].node, parent->children_18[raw].key);
    return declaration ? declaration->editor : 0;
}

void Focalized_menuEditorApplied(FM_MenuId row)
{
    const struct x70_menu_node *node = 0;
    unsigned int raw;
    if (!FM_StockMenu_nativeRow(row, &node, &raw) || !node) return;
    for (unsigned int depth = 0; node && depth < 9; ++depth) {
        if (node == &ui_setup_menu_node) {
            (void)Focalized_directRecordSettingsRefresh();
            return;
        }
        node = node->parent_14;
    }
}

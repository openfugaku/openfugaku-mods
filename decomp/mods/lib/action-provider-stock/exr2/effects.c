/* EXR II: what stock's menu does besides writing a committed setting, and
 * the rows that are options of their page's setting. */
#include "../include/fm_stock_action.h"
#include "fm_stock_action_facts.h"
#include "fm_stock_settings_exr2.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"

extern struct x70_menu_node ui_setup_menu_node;
extern void ui_apply_setting(unsigned int setting, unsigned int key);
extern void ui_input_swap_state(int state);

#define MENU_DEPTH 9

static int FM_StockAction_inSetup(const struct x70_menu_node *node)
{
    int depth;
    for (depth = 0; node && depth < MENU_DEPTH; ++depth) {
        if (node == &ui_setup_menu_node) return 1;
        node = node->parent_14;
    }
    return 0;
}

void FM_StockAction_applied(const struct x70_menu_row *row, unsigned int setting,
                            unsigned int key)
{
    (void)key;
    FM_StockSettingsExr2_applied(setting, FM_StockAction_inSetup(row->parent));
}

/* FOCUS PEAK HIGHLIGHT's table holds only its strength and color. Which
 * assist runs is MF ASSIST, the setting its row is an option of. */
int FM_StockAction_selectPageOption(const struct x70_menu_row *row)
{
    if (x70_menu_node_setting(row->parent) != FM_STOCK_SETTING_MF_ASSIST) return 0;
    ui_apply_setting(FM_STOCK_SETTING_MF_ASSIST, row->key);
    ui_input_swap_state(0);
    return 1;
}

/* MF ASSIST's two modes and the first TIME DIFFERENCE row are options of
 * the setting their page holds. */
int FM_StockAction_commitsPageSetting(const struct x70_menu_row *row)
{
    unsigned int setting = x70_menu_node_setting(row->parent);
    return (setting == FM_STOCK_SETTING_MF_ASSIST && row->key <= 1u) ||
        (setting == FM_STOCK_SETTING_WORLDSELECT && row->key == 0u);
}

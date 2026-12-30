/* lib/menu-buttons on the X-T20 2.11: BUTTON/DIAL SETTING.
 *
 * The node is an identity for X70_MENU_ITEM parents. This optional binding owns
 * the native pointer hooks and exact stock prefix; the shared engine appends rows.
 * Layout/identity evidence: menu_tree.nodes.73, X-T20 2.11 facts. */
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "x70mod.h"

struct xpp_menu_list ui_button_dial_menu_node = { XPP_MENU_SETUP_BUTTONS };

extern char setup_button_table[];
extern const struct menu_row setup_button_rows[];
extern const struct menu_resource setup_button_resources[];
extern char recmenu_qmenu_set_table[], setup_funcbtn_set_table[], setup_selectbutton_table[];
extern char setup_cmd_dial_table[], setup_halfpushaf_table[], setup_halfpushae_table[];
extern char unmount_shutter_table[], setup_focus_ring_table[], recmenu_aelock_type_table[];
extern char setup_fnum_table[], setup_touch_panel_mode_table[];

enum { STOCK_ROWS = 11 };
struct menu_row xpp_menu_buttons_rows[STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    {0xef, (unsigned int)recmenu_qmenu_set_table},
    {0xf0, (unsigned int)setup_funcbtn_set_table},
    {0xf2, (unsigned int)setup_selectbutton_table},
    {0xf1, (unsigned int)setup_cmd_dial_table},
    {0xf4, (unsigned int)setup_halfpushaf_table},
    {0xf5, (unsigned int)setup_halfpushae_table},
    {0xf6, (unsigned int)unmount_shutter_table},
    {0xf7, (unsigned int)setup_focus_ring_table},
    {0xf9, (unsigned int)recmenu_aelock_type_table},
    {0xfb, (unsigned int)setup_fnum_table},
    {0xfc, (unsigned int)setup_touch_panel_mode_table},
    {XPP_MENU_ROW_END, 0},
};
struct menu_resource xpp_menu_buttons_resources[STOCK_ROWS + XPP_MENU_ENTRIES];
const struct xpp_menu_stock_list xpp_menu_buttons_list = {
    setup_button_table, setup_button_resources, STOCK_ROWS, 2, XPP_BUTTONS_LIST_HEAD,
    xpp_menu_buttons_rows, xpp_menu_buttons_resources, setup_button_rows,
};
FM_HOOK_WORD((unsigned int)setup_button_table + __builtin_offsetof(struct menu_table, rows),
              xpp_menu_buttons_rows, setup_button_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_button_table + __builtin_offsetof(struct menu_table, resources),
              xpp_menu_buttons_resources, setup_button_resources, FM_PHASE_STARTUP);

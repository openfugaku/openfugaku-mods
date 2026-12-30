/* lib/menu-buttons on the X-T2 4.41: BUTTON/DIAL SETTING.
 *
 * As xpp/buttons.c on the X-T20 2.11, with the X-T2's 17 stock rows of setup_button_table
 * (0xeb6cec, UI_MENU_TBLID_UIMENUCOM_SETUP_BUTTON_TBL): keys and child tables read from its
 * rows 0xe938c0 in the firmware image, in stock order. The X-T2 adds focus-point, shutter-speed,
 * ISO-dial, no-card shutter, aperture-setting and function-lock rows the X-T20 lacks, and has
 * no touch panel row. The node is an identity for X70_MENU_ITEM parents. */
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "x70mod.h"

struct xpp_menu_list ui_button_dial_menu_node = { XPP_MENU_SETUP_BUTTONS };

extern char setup_button_table[];
extern const struct menu_row setup_button_rows[];
extern const struct menu_resource setup_button_resources[];
extern char recmenu_8focuspoint_table[], recmenu_qmenu_set_table[], setup_funcbtn_set_table[];
extern char setup_selectbutton_table[], setup_cmd_dial_table[], setup_sstuning_table[];
extern char setup_iso_dial_table[], setup_iso_dial_low_table[], setup_iso_dial_auto_table[];
extern char setup_halfpushaf_table[], setup_halfpushae_table[], unmount_shutter_table[];
extern char nocard_shutter_table[], setup_focus_ring_table[], recmenu_aelock_type_table[];
extern char exfunc_fnum_set_table[], setup_funclock_table[];

enum { STOCK_ROWS = 17 };
struct menu_row xpp_menu_buttons_rows[STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    {0xf5, (unsigned int)recmenu_8focuspoint_table},
    {0xf6, (unsigned int)recmenu_qmenu_set_table},
    {0xf7, (unsigned int)setup_funcbtn_set_table},
    {0xf9, (unsigned int)setup_selectbutton_table},
    {0xf8, (unsigned int)setup_cmd_dial_table},
    {0xfa, (unsigned int)setup_sstuning_table},
    {0xfb, (unsigned int)setup_iso_dial_table},
    {0xfc, (unsigned int)setup_iso_dial_low_table},
    {0xfd, (unsigned int)setup_iso_dial_auto_table},
    {0xfe, (unsigned int)setup_halfpushaf_table},
    {0xff, (unsigned int)setup_halfpushae_table},
    {0x100, (unsigned int)unmount_shutter_table},
    {0x101, (unsigned int)nocard_shutter_table},
    {0x102, (unsigned int)setup_focus_ring_table},
    {0x104, (unsigned int)recmenu_aelock_type_table},
    {0x106, (unsigned int)exfunc_fnum_set_table},
    {0x82, (unsigned int)setup_funclock_table},
    {XPP_MENU_ROW_END, 0},
};
struct menu_resource xpp_menu_buttons_resources[STOCK_ROWS + XPP_MENU_ENTRIES];
const struct xpp_menu_stock_list xpp_menu_buttons_list = {
    setup_button_table, setup_button_resources, STOCK_ROWS, 2, XPP_BUTTONS_LIST_HEAD,
    xpp_menu_buttons_rows, xpp_menu_buttons_resources,
};
FM_HOOK_WORD((unsigned int)setup_button_table + __builtin_offsetof(struct menu_table, rows),
              xpp_menu_buttons_rows, setup_button_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_button_table + __builtin_offsetof(struct menu_table, resources),
              xpp_menu_buttons_resources, setup_button_resources, FM_PHASE_STARTUP);

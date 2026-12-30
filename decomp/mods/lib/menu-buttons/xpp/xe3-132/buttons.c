/* Both X-E3 1.32 payloads carry the same BUTTON/DIAL SETTING prefix.
 * Table 265 points to 14 rows at 0x00ef52c4 and resources at 0x00f1063c.
 * The native row captions are in resource word 2. */
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "x70mod.h"

struct xpp_menu_list ui_button_dial_menu_node = { XPP_MENU_SETUP_BUTTONS };

extern char setup_button_table[];
extern const struct menu_row setup_button_rows[];
extern const struct menu_resource setup_button_resources[];

enum { STOCK_ROWS = 14 };
struct menu_row xpp_menu_buttons_rows[STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    {0xf1, 0xef7d84},
    {0xf2, 0xed6e0c},
    {0xf3, 0xed4b84},
    {0xf4, 0xf15b8c},
    {0xf6, 0xed53f8},
    {0xfa, 0xefdbcc},
    {0xfb, 0xef818c},
    {0xfc, 0xf015c0},
    {0xfd, 0xf0dc34},
    {0xfe, 0xed4d68},
    {0xff, 0xee2260},
    {0x101, 0xf0b06c},
    {0x103, 0xed64e4},
    {0x104, 0xef35f0},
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

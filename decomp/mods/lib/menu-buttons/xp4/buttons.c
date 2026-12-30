/* lib/menu-buttons on the X-Processor 4 bodies (xt4-212, xt3-511): SET UP > BUTTON/DIAL SETTING.
 *
 * As xpp/buttons.c on the X-T20 2.11 and xpp/xt2-441/buttons.c: the node is an identity for X70_MENU_ITEM parents, and
 * this optional binding owns the list's row and resource words (only on a card that links it: decomp/mods/controls) with the
 * exact stock prefix; the shared engine appends the rows that name it.
 *
 * The stock list is the target's declared data (decomp/mods/targets/<id>.json and .h defines, evidence in
 * tools/bringup/mod_target.py): setup_button_table (located) has XPP_BUTTONS_STOCK_COUNT rows (19 on the X-T4 2.12, 21 on
 * the X-T3 5.11), {key, child table} pairs at XPP_BUTTONS_ROWS ended by {0x7ffffffe, 0}, and resource records of 12 words
 * at XPP_BUTTONS_RESOURCES with the row label in word 2. The stock keys of these bodies stay below 0x1f0, so
 * X70_BUTTON_MENU_FIRST_KEY (0x1f0) is clear of them.
 */
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "x70mod.h"

#if !defined(XPP_BUTTONS_STOCK_ROWS) || !defined(XPP_BUTTONS_STOCK_COUNT) || !defined(XPP_BUTTONS_ROWS) || \
    !defined(XPP_BUTTONS_RESOURCES)
#error "the target declares the BUTTON/DIAL SETTING list (XPP_BUTTONS_STOCK_ROWS, _STOCK_COUNT, _ROWS, _RESOURCES)"
#endif

struct xpp_menu_list ui_button_dial_menu_node = { XPP_MENU_SETUP_BUTTONS };

extern char setup_button_table[];

#define SETUP_BUTTON_ROWS ((const struct menu_row *)XPP_BUTTONS_ROWS)
#define SETUP_BUTTON_RESOURCES ((const struct menu_resource *)XPP_BUTTONS_RESOURCES)

enum { STOCK_ROWS = XPP_BUTTONS_STOCK_COUNT };
/* Room for the engine's rows on this list: the declared entries (list_room, lib/menu/xpp; no XPP_MENU_LAYOUT here). */
#pragma GCC diagnostic ignored "-Wmissing-braces"
struct menu_row xpp_menu_buttons_rows[STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    XPP_BUTTONS_STOCK_ROWS,
    {XPP_MENU_ROW_END, 0},
};
struct menu_resource xpp_menu_buttons_resources[STOCK_ROWS + XPP_MENU_ENTRIES] X70_DATA_REGION_LATE(menu_buttons_resources);
const struct xpp_menu_stock_list xpp_menu_buttons_list = {
    setup_button_table, SETUP_BUTTON_RESOURCES, STOCK_ROWS, 2, XPP_BUTTONS_LIST_HEAD,
    xpp_menu_buttons_rows, xpp_menu_buttons_resources, SETUP_BUTTON_ROWS,
};
FM_HOOK_WORD((unsigned int)setup_button_table + __builtin_offsetof(struct menu_table, rows),
              xpp_menu_buttons_rows, SETUP_BUTTON_ROWS, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_button_table + __builtin_offsetof(struct menu_table, resources),
              xpp_menu_buttons_resources, SETUP_BUTTON_RESOURCES, FM_PHASE_STARTUP);

/* lib/menu on the X-T3 5.11: EDIT/SAVE CUSTOM SETTING's slot page (UI_SETP_CUSTOM_SAVE_PARAM, table ID
 * 0x1aa), the page a custom setting C1-C7 opens to show and change what it holds.
 *
 * The stock rows and records are packed back to back (15 rows, then their 0x30-byte records), so a row added there
 * needs copies: the table's row and record words point at these arrays, which restate the stock rows, and an
 * XPP_MENU_ENTRY whose .custom_save_after_key names a stock row gets a row after it. Each stock row's picker edits the
 * live setting (the edit page loads the slot into the live values and the save copies them back), so a mod row
 * edits its live value through the entry's own get and set. */
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include "x70mod.h"

enum { STOCK_ROWS = 15 };
extern char custom_save_param_table[];
extern const struct menu_row custom_save_param_rows[];
extern const struct menu_resource custom_save_param_resources[];

/* Keys and option tables of the stock rows, in the stock order. */
struct menu_row xpp_menu_custom_save_rows[STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    {0x0, 0},
    {0x2, 0x134a890}, {0x3, 0x134e1c8}, {0x4, 0x134ad88}, {0x5, 0x134a408}, {0x6, 0x134ae88},
    {0x7, 0x134a508}, {0x8, 0x134e090}, {0xb, 0x134b068}, {0xc, 0x134d428}, {0x9, 0x134a758},
    {0xa, 0x134d678}, {0xd, 0x134d248}, {0xe, 0x134c5c8}, {0xf, 0},
    {XPP_MENU_ROW_END, 0},
};
struct menu_resource xpp_menu_custom_save_resources[STOCK_ROWS + XPP_MENU_ENTRIES];
/* The stock option tables carry this header (index, kind, flags). */
const struct xpp_menu_stock_list xpp_menu_custom_save_list = {
    custom_save_param_table, custom_save_param_resources, STOCK_ROWS, 2, XPP_CUSTOM_SAVE_LIST_HEAD,
    xpp_menu_custom_save_rows, xpp_menu_custom_save_resources,
};
FM_HOOK_WORD((unsigned int)custom_save_param_table + XPP_MENU_ROWS_OFFSET, xpp_menu_custom_save_rows,
              custom_save_param_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)custom_save_param_table + XPP_MENU_RESOURCES_OFFSET, xpp_menu_custom_save_resources,
              custom_save_param_resources, FM_PHASE_STARTUP);

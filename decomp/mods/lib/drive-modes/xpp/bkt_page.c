/* The BKT SETTING page as a lib/menu list: a mod's page item whose parent is
 * xpp_menu_bkt_node gets a row there. */
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_hook.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_header.h"
#include "xpp_menu_lists.h"
#include "fm_bkt_modes.h"

#ifndef XPP_BKT_PAGE_LABEL_WORD
#define XPP_BKT_PAGE_LABEL_WORD 2
#endif

/* The page's value lists open over it: their index names this page. */
#ifndef XPP_BKT_OPTION_HEAD
#define XPP_BKT_OPTION_HEAD XPP_SETUP_OPTION_HEAD
#endif

#define COUNT_STOCK_ROW(...) + 1
enum { PAGE_ROWS = 0 XPP_BKT_PAGE_ROWS(COUNT_STOCK_ROW), EXTRA_ROWS = 8 };
#undef COUNT_STOCK_ROW

extern char bkt1_setting_table[], bkt1_setting_rows[], bkt1_setting_resources[];
#define DECLARE_BKT_TABLE(key, table) extern char table[];
XPP_BKT_PAGE_ROWS(DECLARE_BKT_TABLE)
#undef DECLARE_BKT_TABLE

struct xpp_menu_list xpp_menu_bkt_node = { XPP_MENU_SETUP_BKT };

/* The stock rows restated so the boot table walk reads a valid list before the
 * engine's first prepare copies them again and appends the item rows. */
#define PAGE_ROW(key, table) {key, (unsigned int)table},
X70_SHARED struct menu_row xpp_bkt_page_rows[PAGE_ROWS + EXTRA_ROWS + 1] = {
    XPP_BKT_PAGE_ROWS(PAGE_ROW)
    {0x7ffffffe, 0},
};
#undef PAGE_ROW
X70_SHARED struct menu_resource xpp_bkt_page_records[PAGE_ROWS + EXTRA_ROWS];

/* The engine reads this binding as xpp_menu_bkt_list (weak). The stock row
 * and resource arrays are firmware pointers, filled at init. */
struct xpp_menu_stock_list xpp_menu_bkt_list = {
    bkt1_setting_table, (const struct menu_resource *)bkt1_setting_resources, PAGE_ROWS,
    XPP_BKT_PAGE_LABEL_WORD, XPP_BKT_OPTION_HEAD, xpp_bkt_page_rows, xpp_bkt_page_records,
    (const struct menu_row *)bkt1_setting_rows,
};

FM_HOOK_WORD((unsigned int)bkt1_setting_table + XPP_MENU_ROWS_OFFSET, xpp_bkt_page_rows,
              bkt1_setting_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)bkt1_setting_table + XPP_MENU_RESOURCES_OFFSET, xpp_bkt_page_records,
              bkt1_setting_resources, FM_PHASE_STARTUP);

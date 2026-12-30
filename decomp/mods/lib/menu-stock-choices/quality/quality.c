/* IMAGE QUALITY as a stock option list on X-E3 1.32 (UI_SETP_QUALITY 0x203), X-T20
 * 2.11 (0x1ca), X-T3 5.11 (0x2da) and X-S10 3.11 (0x42c). Both X-E3 selectors have identical descriptors and initial arrays.
 *
 * Four table headers show the setting's values (message numbers: the X-T20's; the X-T3's lists
 * are 0x6c4.., 0x6c8.., title 0x488 and 0x4d9.., with the same words):
 *   RECMENU_QUALITY_TBL (the I.Q. page) and its MY MENU copy share one
 *     row and record array: word 1 the list column (messages 0x69a.., RAW an icon),
 *     word 2 the popup row (0x69e..);
 *   FUNCTION_QUALITY_TBL (the Fn chooser): word 0 the title 0x46f, word 2 the row
 *     (0x4c4..), word 4 the row icon;
 *   QUICKMENU_QUALITY_TBL (the Q list): word 0 the title, word 4 the 80x48 tile icon.
 * The five stock keys are target facts (../include/xpp_quality_keys.h), children 0. The rows are
 * restated because the boot table walk may read a list before any library code runs;
 * stock_rows.c compares them with the stock arrays before it adds a row, and
 * tests/test_stock_choices.py with the firmware. Card words repoint each header's rows
 * (+0x10) and records (+0x14) at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "xpp_quality_keys.h"

#define EXTRA 8         /* extra rows per list: ULTRAFINE needs 2 */
#define STOCK 5
#define QUALITY_ROWS_(fine, normal, fine_raw, normal_raw, raw) \
    { {fine, 0}, {normal, 0}, {fine_raw, 0}, {normal_raw, 0}, {raw, 0}, {XPP_STOCK_ROW_END, 0} }
#define QUALITY_ROWS(keys) QUALITY_ROWS_(keys)

extern char recmenu_quality_table[], recmenu_quality_alt_table[], fn_quality_table[], quickmenu_quality_table[];
extern const struct xpp_stock_row recmenu_quality_rows[], fn_quality_rows[], quickmenu_quality_rows[];
extern const struct xpp_stock_record recmenu_quality_resources[], fn_quality_resources[], quickmenu_quality_resources[];

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_quality_menu_rows[STOCK + EXTRA + 1] = QUALITY_ROWS(XPP_QUALITY_KEYS);
struct xpp_stock_row xpp_stock_quality_fn_rows[STOCK + EXTRA + 1] = QUALITY_ROWS(XPP_QUALITY_KEYS);
struct xpp_stock_row xpp_stock_quality_quick_rows[STOCK + EXTRA + 1] = QUALITY_ROWS(XPP_QUALITY_KEYS);
struct xpp_stock_record xpp_stock_quality_menu_records[STOCK + EXTRA];
struct xpp_stock_record xpp_stock_quality_fn_records[STOCK + EXTRA];
struct xpp_stock_record xpp_stock_quality_quick_records[STOCK + EXTRA];

static const char *const menu_headers[] = { recmenu_quality_table, recmenu_quality_alt_table, 0 };
static const char *const fn_headers[] = { fn_quality_table, 0 };
static const char *const quick_headers[] = { quickmenu_quality_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_quality_rows, recmenu_quality_resources, STOCK, EXTRA,
      xpp_stock_quality_menu_rows, xpp_stock_quality_menu_records, menu_headers,
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = -1,
      .insert_above_like = 1 },
                                                             /* list column, popup row */
    { fn_quality_rows, fn_quality_resources, STOCK, EXTRA,
      xpp_stock_quality_fn_rows, xpp_stock_quality_fn_records, fn_headers,
      .text_word = 2, .second_word = -1, .icon_word = 4, .tile_word = -1, .badge_word = -1 },
                                                             /* row, row icon; word 0 title */
    { quickmenu_quality_rows, quickmenu_quality_resources, STOCK, EXTRA,
      xpp_stock_quality_quick_rows, xpp_stock_quality_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
                                                             /* tile icon; word 0 title */
};

XPP_STOCK_BINDING(image_quality, XPP_SETP_QUALITY, lists);

FM_HOOK_WORD((unsigned int)recmenu_quality_table + XPP_MENU_ROWS_OFFSET, xpp_stock_quality_menu_rows, recmenu_quality_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_quality_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_quality_menu_records, recmenu_quality_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_quality_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_quality_menu_rows, recmenu_quality_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_quality_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_quality_menu_records, recmenu_quality_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_quality_table + XPP_MENU_ROWS_OFFSET, xpp_stock_quality_fn_rows, fn_quality_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_quality_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_quality_fn_records, fn_quality_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_quality_table + XPP_MENU_ROWS_OFFSET, xpp_stock_quality_quick_rows, quickmenu_quality_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_quality_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_quality_quick_records, quickmenu_quality_resources, FM_PHASE_STARTUP);

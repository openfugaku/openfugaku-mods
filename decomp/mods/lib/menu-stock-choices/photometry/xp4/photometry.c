/* PHOTOMETRY (UI_SETP_PHOTOMETRYMODE 0x385) as a stock option list for lib/menu-stock-choices on the X-Pro3 2.00
 * (../photometry.c is the X-T20 2.11's; ../../README.md). The X-S10 3.11 builds this file too: its four lists have
 * the same keys and record words, and XPP_SETP_PHOTOMETRY gives its property (0x3ee).
 *
 * Four table headers have property 0x385 (X-Pro3 2.00 image):
 *   photometry_menu_table (id 0x15f) and photometry_menu_alias_table (id 0xf2, the MY MENU header) share rows
 *     0x13e2b68 and records 0x13e2b90; word 1 the list badge (0xff000964..), word 2 the text (0x5a4..);
 *   photometry_fn_table (id 0x32, the Fn chooser): rows 0x13a90d8, records 0x13a9100; word 0 the title 0x48b,
 *     word 2 the text, word 4 the row icon (0xff0007a1..);
 *   quickmenu_photometry_table (id 0x8f, the Q list): rows 0x13bf968, records 0x13bf990; word 4 the tile
 *     (0xff000843..).
 * Every list has keys 0..3 with child 0, as on the X-T20. Key 5 is HIGHLIGHT and key 6 RAW HIGHLIGHT when linked,
 * the X-T20's keys; whether stock reserves key 4 here as it does there is not yet checked. The record words match
 * the X-T20's lists, so the word map is the same. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define STOCK 4
#define EXTRA 2
#define PHOTOMETRY_ROWS { {0, 0}, {1, 0}, {2, 0}, {3, 0}, {XPP_STOCK_ROW_END, 0} }

extern char photometry_menu_table[], photometry_menu_alias_table[];
extern char photometry_fn_table[], quickmenu_photometry_table[];
extern const struct xpp_stock_row photometry_option_rows[], photometry_fn_rows[], photometry_q_rows[];
extern const struct xpp_stock_record photometry_option_records[], photometry_fn_records[], photometry_q_records[];

/* Global: an audit's stock_reads may name these arrays (stock reads the copies). */
struct xpp_stock_row xpp_stock_photometry_menu_rows[STOCK + EXTRA + 1] = PHOTOMETRY_ROWS;
struct xpp_stock_row xpp_stock_photometry_fn_rows[STOCK + EXTRA + 1] = PHOTOMETRY_ROWS;
struct xpp_stock_row xpp_stock_photometry_q_rows[STOCK + EXTRA + 1] = PHOTOMETRY_ROWS;
struct xpp_stock_record xpp_stock_photometry_menu_records[STOCK + EXTRA];
struct xpp_stock_record xpp_stock_photometry_fn_records[STOCK + EXTRA];
struct xpp_stock_record xpp_stock_photometry_q_records[STOCK + EXTRA];

static const char *const menu_headers[] = { photometry_menu_table, photometry_menu_alias_table, 0 };
static const char *const fn_headers[] = { photometry_fn_table, 0 };
static const char *const quick_headers[] = { quickmenu_photometry_table, 0 };

static const struct xpp_stock_list lists[] = {
    { photometry_option_rows, photometry_option_records, STOCK, EXTRA,
      xpp_stock_photometry_menu_rows, xpp_stock_photometry_menu_records, menu_headers,
      .text_word = 2, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = 1 },
    { photometry_fn_rows, photometry_fn_records, STOCK, EXTRA,
      xpp_stock_photometry_fn_rows, xpp_stock_photometry_fn_records, fn_headers,
      .text_word = 2, .second_word = -1, .icon_word = 4, .tile_word = -1, .badge_word = -1 },
    { photometry_q_rows, photometry_q_records, STOCK, EXTRA,
      xpp_stock_photometry_q_rows, xpp_stock_photometry_q_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
};

#ifndef XPP_SETP_PHOTOMETRY
#define XPP_SETP_PHOTOMETRY 0x385u
#endif
XPP_STOCK_BINDING(photometry, XPP_SETP_PHOTOMETRY, lists);

FM_HOOK_WORD((unsigned int)photometry_menu_table + XPP_MENU_ROWS_OFFSET, xpp_stock_photometry_menu_rows, photometry_option_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_menu_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_photometry_menu_records, photometry_option_records, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_menu_alias_table + XPP_MENU_ROWS_OFFSET, xpp_stock_photometry_menu_rows, photometry_option_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_menu_alias_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_photometry_menu_records, photometry_option_records, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_fn_table + XPP_MENU_ROWS_OFFSET, xpp_stock_photometry_fn_rows, photometry_fn_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_fn_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_photometry_fn_records, photometry_fn_records, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_photometry_table + XPP_MENU_ROWS_OFFSET, xpp_stock_photometry_q_rows, photometry_q_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_photometry_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_photometry_q_records, photometry_q_records, FM_PHASE_STARTUP);

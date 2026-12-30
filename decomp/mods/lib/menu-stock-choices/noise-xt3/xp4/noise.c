/* NOISE REDUCTION (UI_SETP_NR) as a stock option list for lib/menu-stock-choices on the
 * X-E4 2.01, X-S10 3.11, X-T4 2.12 and X-T30 II 2.04 (../README.md; the X-T3 binding is
 * ../noise-xt3/noise.c). The body's include/<target>/noise_body.h names the property; the
 * three table headers and their record layouts are the same on all four bodies.
 *
 * Three table headers have the body's property (X-E4 2.01 image: 0x3c1):
 *   recmenu_nr_table (id 379, RECMENU_NR_TBL, the I.Q. page) and recmenu_nr_alt_table (the
 *     MY MENU header) share one row and record array: 9 rows, keys 8..0 (+4 at the top);
 *     words 1 the list text, 2 the popup text;
 *   quickmenu_nr_table (id 142, QUICKMENU_NR_TBL, the Q list): the same 9 keys; word 0 the
 *     title, word 3 the frame, word 4 the tile icon.
 * The X-T3's fourth header, the custom-setting editor's picker (C_SAVE_PARAM_NR_TBL), has no
 * X-E4 counterpart: the body's table enum names no such table and no other header carries
 * 0x3c1. NR has no Fn chooser.
 *
 * The rows are restated because the boot table walk may read a list before any library code
 * runs; stock_rows.c compares key and child with the stock arrays before it adds a row. Card
 * words repoint each header's rows and records at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "noise_body.h"

#define EXTRA 8         /* extra rows per list */
#define LEVELS 9

extern char recmenu_nr_table[], recmenu_nr_alt_table[], quickmenu_nr_table[];
extern const struct xpp_stock_row recmenu_nr_rows[], quickmenu_nr_rows[];
extern const struct xpp_stock_record recmenu_nr_resources[], quickmenu_nr_resources[];

#define LEVEL_ROWS { {8, 0}, {7, 0}, {6, 0}, {5, 0}, {4, 0}, {3, 0}, {2, 0}, {1, 0}, {0, 0}, \
    {XPP_STOCK_ROW_END, 0} }

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_noise_menu_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_noise_quick_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_noise_menu_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_noise_quick_records[LEVELS + EXTRA];

static const char *const menu_headers[] = { recmenu_nr_table, recmenu_nr_alt_table, 0 };
static const char *const quick_headers[] = { quickmenu_nr_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_nr_rows, recmenu_nr_resources, LEVELS, EXTRA,
      xpp_stock_noise_menu_rows, xpp_stock_noise_menu_records, menu_headers,
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = -1 },
    { quickmenu_nr_rows, quickmenu_nr_resources, LEVELS, EXTRA,
      xpp_stock_noise_quick_rows, xpp_stock_noise_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
};

XPP_STOCK_BINDING(noise_reduction, NOISE_BODY_PROPERTY, lists);

FM_HOOK_WORD((unsigned int)recmenu_nr_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_menu_rows, recmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_menu_records, recmenu_nr_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_menu_rows, recmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_menu_records, recmenu_nr_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_nr_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_quick_rows, quickmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_nr_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_quick_records, quickmenu_nr_resources, FM_PHASE_STARTUP);

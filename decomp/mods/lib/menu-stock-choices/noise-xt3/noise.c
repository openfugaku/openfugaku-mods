/* NOISE REDUCTION (property 0x292) as a stock option list for lib/menu-stock-choices on the
 * X-T3 5.11 (../README.md; the X-T20 binding is ../noise/noise.c).
 *
 * Four table headers have property 0x292 (X-T3 5.11 image, tests/test_noise_tables.py):
 *   recmenu_nr_table (id 293, RECMENU_NR_TBL, the I.Q. page) and recmenu_nr_alt_table (id 184,
 *     the MY MENU header) share one row and record array: 9 rows, keys 8..0 (+4 at the top);
 *     words 1 the list text (0x661..0x669), 2 the popup text (0x658..0x660);
 *   quickmenu_nr_table (id 104, QUICKMENU_NR_TBL, the Q list): the same 9 keys; word 0 the
 *     title 0xbc8, word 3 the frame 0xff000795, word 4 the 80x48 tile icon
 *     (0xff000796..0xff00079e).
 * The fourth (id 606, csave_nr_table, own rows and records of the same shape) is the
 * custom-setting editor's picker: it is bound too, so a slot page lists the extra rows (the
 * values follow C1-C7 through lib/custom-setting-extras). NR has no Fn chooser.
 *
 * The rows are restated because the boot table walk may read a list before any library code
 * runs; stock_rows.c compares key and child with the stock arrays before it adds a row. Card
 * words repoint each header's rows and records at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "noise_body.h"

#define EXTRA 8         /* extra rows per list */
#define LEVELS 9

extern char recmenu_nr_table[], recmenu_nr_alt_table[], quickmenu_nr_table[], csave_nr_table[];
extern const struct xpp_stock_row recmenu_nr_rows[], quickmenu_nr_rows[], csave_nr_rows[];
extern const struct xpp_stock_record recmenu_nr_resources[], quickmenu_nr_resources[], csave_nr_resources[];

#define LEVEL_ROWS { {8, 0}, {7, 0}, {6, 0}, {5, 0}, {4, 0}, {3, 0}, {2, 0}, {1, 0}, {0, 0}, \
    {XPP_STOCK_ROW_END, 0} }

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_noise_menu_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_noise_quick_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_noise_csave_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_noise_menu_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_noise_csave_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_noise_quick_records[LEVELS + EXTRA];

static const char *const menu_headers[] = { recmenu_nr_table, recmenu_nr_alt_table, 0 };
static const char *const quick_headers[] = { quickmenu_nr_table, 0 };
static const char *const csave_headers[] = { csave_nr_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_nr_rows, recmenu_nr_resources, LEVELS, EXTRA,
      xpp_stock_noise_menu_rows, xpp_stock_noise_menu_records, menu_headers,
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = -1 },
    { quickmenu_nr_rows, quickmenu_nr_resources, LEVELS, EXTRA,
      xpp_stock_noise_quick_rows, xpp_stock_noise_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
    { csave_nr_rows, csave_nr_resources, LEVELS, EXTRA,
      xpp_stock_noise_csave_rows, xpp_stock_noise_csave_records, csave_headers,
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = -1 },
};

XPP_STOCK_BINDING(noise_reduction, NOISE_BODY_PROPERTY, lists);

FM_HOOK_WORD((unsigned int)recmenu_nr_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_menu_rows, recmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_menu_records, recmenu_nr_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_menu_rows, recmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_menu_records, recmenu_nr_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_nr_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_quick_rows, quickmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_nr_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_quick_records, quickmenu_nr_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)csave_nr_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_csave_rows, csave_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)csave_nr_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_csave_records, csave_nr_resources, FM_PHASE_STARTUP);

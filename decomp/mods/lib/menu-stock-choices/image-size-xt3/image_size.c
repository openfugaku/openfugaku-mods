/* IMAGE SIZE (property 0x2d5) as a stock option list for lib/menu-stock-choices on the X-T3 5.11
 * (../README.md; the binding is for a mod that hides rows, as no extra key is declared).
 *
 * Four table headers have property 0x2d5 (X-T3 5.11 image, tests/test_image_size_tables.py):
 *   recmenu_pixel_table (id 279, RECMENU_PIXEL_TBL, the I.Q. page) and recmenu_pixel_alt_table
 *     (id 170, the MY MENU header) share one row and record array: 12 rows, keys 12 13 14 1 2 3
 *     5 6 7 9 10 11 (key = size * 4 + aspect: 0 L, 1 M, 2 S, 3 the 1.25x size; aspect 1 3:2,
 *     2 16:9, 3 1:1); word 1 the row's pictogram, word 2 its text;
 *   quickmenu_pixel_table (id 106, QUICKMENU_PIXEL_TBL, the Q list): the same 12 keys; word 0
 *     the title 0xbbe, word 4 the 80x48 tile icon;
 *   fn_pixel_table (id 9, UIMENUCOM_FUNCTION_PXL_TBL, the Fn chooser, own rows and records):
 *     the same 12 keys; words 2 and 4 the plate icon.
 * No header has children. The rows are restated because the boot table walk may read a list
 * before any library code runs; stock_rows.c compares key and child with the stock arrays before
 * it lays a list out. Card words repoint each header's rows and records at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 0         /* no extra rows: the lists only lose rows */
#define KEYS 12

extern char recmenu_pixel_table[], recmenu_pixel_alt_table[], quickmenu_pixel_table[], fn_pixel_table[];
extern const struct xpp_stock_row recmenu_pixel_rows[], quickmenu_pixel_rows[], fn_pixel_rows[];
extern const struct xpp_stock_record recmenu_pixel_resources[], quickmenu_pixel_resources[], fn_pixel_resources[];

#define SIZE_ROWS { {12, 0}, {13, 0}, {14, 0}, {1, 0}, {2, 0}, {3, 0}, {5, 0}, {6, 0}, {7, 0}, \
    {9, 0}, {10, 0}, {11, 0}, {XPP_STOCK_ROW_END, 0} }

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_size_menu_rows[KEYS + EXTRA + 1] = SIZE_ROWS;
struct xpp_stock_row xpp_stock_size_quick_rows[KEYS + EXTRA + 1] = SIZE_ROWS;
struct xpp_stock_row xpp_stock_size_fn_rows[KEYS + EXTRA + 1] = SIZE_ROWS;
struct xpp_stock_record xpp_stock_size_menu_records[KEYS + EXTRA];
struct xpp_stock_record xpp_stock_size_quick_records[KEYS + EXTRA];
struct xpp_stock_record xpp_stock_size_fn_records[KEYS + EXTRA];

static const char *const menu_headers[] = { recmenu_pixel_table, recmenu_pixel_alt_table, 0 };
static const char *const quick_headers[] = { quickmenu_pixel_table, 0 };
static const char *const fn_headers[] = { fn_pixel_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_pixel_rows, recmenu_pixel_resources, KEYS, EXTRA,
      xpp_stock_size_menu_rows, xpp_stock_size_menu_records, menu_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = -1 },
    { quickmenu_pixel_rows, quickmenu_pixel_resources, KEYS, EXTRA,
      xpp_stock_size_quick_rows, xpp_stock_size_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = -1 },
    { fn_pixel_rows, fn_pixel_resources, KEYS, EXTRA,
      xpp_stock_size_fn_rows, xpp_stock_size_fn_records, fn_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = -1 },
};

XPP_STOCK_BINDING(image_size, 0x2d5, lists);

FM_HOOK_WORD((unsigned int)recmenu_pixel_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_menu_rows, recmenu_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_pixel_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_menu_records, recmenu_pixel_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_pixel_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_menu_rows, recmenu_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_pixel_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_menu_records, recmenu_pixel_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_pixel_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_quick_rows, quickmenu_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_pixel_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_quick_records, quickmenu_pixel_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_pixel_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_fn_rows, fn_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_pixel_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_fn_records, fn_pixel_resources, FM_PHASE_STARTUP);

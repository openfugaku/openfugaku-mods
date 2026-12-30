/* IMAGE SIZE as a stock option list for lib/menu-stock-choices on the bodies whose stock pixel table
 * keys L, M and S at size * 7 + aspect and the 1.25x size at 20 + aspect: the X-Pro3 2.00
 * (property 0x3b9), the X-S10 3.11 (0x427), the X-T4 2.12 (0x40f) and the X-E4 2.01
 * (0x411). ../image_size.c is the X-T3 5.11's (keys
 * size * 4 + aspect); ../../README.md. The binding is for a mod that hides rows, as no extra key is
 * declared. The property is the target's XP4_IMAGE_SIZE_PROPERTY (targets/xpro3-200-xp4.h; the
 * X-S10's and X-E4's located define, tools/bringup/locators/xp4_aspect_capture.py).
 *
 * Four table headers have the property (X-Pro3 2.00 image, target symbol_evidence; X-S10 3.11
 * headers 0x1553078, 0x1553098, 0x152dec8, 0x1511740 and X-T4 2.12 headers 0x152b320, 0x152b340,
 * 0x1507788, 0x14edc60 read in the stock images;
 * X-E4 2.01 target symbol_evidence, the same twelve keys in all four):
 *   recmenu_pixel_table (X-Pro3 id 300, X-S10 0x5e; RECMENU_PIXEL_TBL, the I.Q. page) and
 *     recmenu_pixel_alt_table (the MY MENU header) share one row and record array: 12 rows, keys
 *     21 22 23 1 2 3 8 9 10 15 16 17 (aspect 1 3:2, 2 16:9, 3 1:1); word 1 the row's pictogram,
 *     word 2 its text;
 *   quickmenu_pixel_table (QUICKMENU_PIXEL_TBL, the Q list): the same 12 keys;
 *   fn_pixel_table (UIMENUCOM_FUNCTION_PXL_TBL, the Fn chooser, own rows and records): the same
 *     12 keys.
 * The headers, keys and child words were read in the stock images; the record words are the
 * X-T3's layout and are not rewritten (no extra rows). No header has children. The rows are
 * restated because the boot table walk may read a list before any library code runs; stock_rows.c
 * compares key and child with the stock arrays before it lays a list out. Card words repoint each
 * header's rows and records at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 0         /* no extra rows: the lists only lose rows */
#define KEYS 12

extern char recmenu_pixel_table[], recmenu_pixel_alt_table[], quickmenu_pixel_table[], fn_pixel_table[];
extern const struct xpp_stock_row recmenu_pixel_rows[], quickmenu_pixel_rows[], fn_pixel_rows[];
extern const struct xpp_stock_record recmenu_pixel_resources[], quickmenu_pixel_resources[], fn_pixel_resources[];

#define SIZE_ROWS { {21, 0}, {22, 0}, {23, 0}, {1, 0}, {2, 0}, {3, 0}, {8, 0}, {9, 0}, {10, 0}, \
    {15, 0}, {16, 0}, {17, 0}, {XPP_STOCK_ROW_END, 0} }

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

XPP_STOCK_BINDING(image_size, XP4_IMAGE_SIZE_PROPERTY, lists);

FM_HOOK_WORD((unsigned int)recmenu_pixel_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_menu_rows, recmenu_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_pixel_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_menu_records, recmenu_pixel_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_pixel_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_menu_rows, recmenu_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_pixel_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_menu_records, recmenu_pixel_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_pixel_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_quick_rows, quickmenu_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_pixel_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_quick_records, quickmenu_pixel_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_pixel_table + XPP_MENU_ROWS_OFFSET, xpp_stock_size_fn_rows, fn_pixel_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_pixel_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_size_fn_records, fn_pixel_resources, FM_PHASE_STARTUP);

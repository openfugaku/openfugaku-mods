/* HIGHLIGHT TONE (property 0x31e) and SHADOW TONE (property 0x320) as stock option lists for
 * lib/menu-stock-choices on the X-T3 5.11 (../README.md; the NOISE REDUCTION binding
 * ../noise-xt3/noise.c has the same shape).
 *
 * Each property has six table headers in the X-T3 5.11 image (tests/test_tone_tables.py):
 *   recmenu_<axis>_table (the I.Q. page: HIGHLIGHT id 289, SHADOW id 290) and
 *     recmenu_<axis>_alt_table (the MY MENU header: ids 180 and 181) share one row and record
 *     array: 7 rows, keys 0..6 (+4 at the top, -2 at the bottom); words 1 the list text and 2 the
 *     popup text;
 *   quickmenu_<axis>_table (the Q list: ids 114 and 116): the same 7 keys; word 0 the title,
 *     word 3 the frame, word 4 the tile icon;
 *   csave_<axis>_table (ids 602 and 603): the custom-setting editor's picker, with its own rows
 *     and records of the I.Q. shape; bound too, so a slot page lists the extra rows.
 *
 * The rows are restated because the boot table walk may read a list before any library code
 * runs; stock_rows.c compares key and child with the stock arrays before it adds a row. Card
 * words repoint each header's rows and records at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 6         /* extra rows per list: the six half steps */
#define LEVELS 7

extern char recmenu_highlight_table[], recmenu_highlight_alt_table[], quickmenu_highlight_table[],
    csave_highlight_table[];
extern char recmenu_shadow_table[], recmenu_shadow_alt_table[], quickmenu_shadow_table[], csave_shadow_table[];
extern const struct xpp_stock_row recmenu_highlight_rows[], quickmenu_highlight_rows[], csave_highlight_rows[];
extern const struct xpp_stock_row recmenu_shadow_rows[], quickmenu_shadow_rows[], csave_shadow_rows[];
extern const struct xpp_stock_record recmenu_highlight_resources[], quickmenu_highlight_resources[],
    csave_highlight_resources[];
extern const struct xpp_stock_record recmenu_shadow_resources[], quickmenu_shadow_resources[],
    csave_shadow_resources[];

#define LEVEL_ROWS { {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {XPP_STOCK_ROW_END, 0} }

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_highlight_menu_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_highlight_quick_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_highlight_csave_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_highlight_menu_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_highlight_quick_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_highlight_csave_records[LEVELS + EXTRA];
struct xpp_stock_row xpp_stock_shadow_menu_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_shadow_quick_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_shadow_csave_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_shadow_menu_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_shadow_quick_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_shadow_csave_records[LEVELS + EXTRA];

static const char *const highlight_menu_headers[] = { recmenu_highlight_table, recmenu_highlight_alt_table, 0 };
static const char *const highlight_quick_headers[] = { quickmenu_highlight_table, 0 };
static const char *const highlight_csave_headers[] = { csave_highlight_table, 0 };
static const char *const shadow_menu_headers[] = { recmenu_shadow_table, recmenu_shadow_alt_table, 0 };
static const char *const shadow_quick_headers[] = { quickmenu_shadow_table, 0 };
static const char *const shadow_csave_headers[] = { csave_shadow_table, 0 };

#define TONE_LISTS(axis) { \
    { recmenu_##axis##_rows, recmenu_##axis##_resources, LEVELS, EXTRA, \
      xpp_stock_##axis##_menu_rows, xpp_stock_##axis##_menu_records, axis##_menu_headers, \
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = -1 }, \
    { quickmenu_##axis##_rows, quickmenu_##axis##_resources, LEVELS, EXTRA, \
      xpp_stock_##axis##_quick_rows, xpp_stock_##axis##_quick_records, axis##_quick_headers, \
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 }, \
    { csave_##axis##_rows, csave_##axis##_resources, LEVELS, EXTRA, \
      xpp_stock_##axis##_csave_rows, xpp_stock_##axis##_csave_records, axis##_csave_headers, \
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = -1 }, \
}

static const struct xpp_stock_list highlight_lists[] = TONE_LISTS(highlight);
static const struct xpp_stock_list shadow_lists[] = TONE_LISTS(shadow);

XPP_STOCK_BINDING(highlight_tone, 0x31e, highlight_lists);
XPP_STOCK_BINDING(shadow_tone, 0x320, shadow_lists);

#define TONE_WORDS(axis) \
    FM_HOOK_WORD((unsigned int)recmenu_##axis##_table + XPP_MENU_ROWS_OFFSET, xpp_stock_##axis##_menu_rows, recmenu_##axis##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)recmenu_##axis##_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_##axis##_menu_records, recmenu_##axis##_resources, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)recmenu_##axis##_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_##axis##_menu_rows, recmenu_##axis##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)recmenu_##axis##_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_##axis##_menu_records, recmenu_##axis##_resources, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)quickmenu_##axis##_table + XPP_MENU_ROWS_OFFSET, xpp_stock_##axis##_quick_rows, quickmenu_##axis##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)quickmenu_##axis##_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_##axis##_quick_records, quickmenu_##axis##_resources, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)csave_##axis##_table + XPP_MENU_ROWS_OFFSET, xpp_stock_##axis##_csave_rows, csave_##axis##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)csave_##axis##_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_##axis##_csave_records, csave_##axis##_resources, FM_PHASE_STARTUP)

TONE_WORDS(highlight);
TONE_WORDS(shadow);

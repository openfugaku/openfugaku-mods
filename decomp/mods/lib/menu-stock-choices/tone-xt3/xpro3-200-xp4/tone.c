/* X-Pro3 2.00: HIGHLIGHT TONE (property 0x3fc) and SHADOW TONE (property 0x3fe) as stock option lists for
 * lib/menu-stock-choices, as ../tone.c is for the X-T3 5.11.
 *
 * Every header with these properties in the X-Pro3 2.00 header array (0x1625978):
 *   quickmenu_<axis>_table (the Q list: tables 131 and 133, under the Q item list 0x13ba678 that also holds
 *     PHOTOMETRY's table 143): 7 rows, keys 0..6 (+4 at the top, -2 at the bottom); 0x30-byte records, word 0 the
 *     title, word 3 the title icon, word 4 the tile icon;
 *   recmenu_<axis>_table (tables 458 and 459, kind 4) under TONE CURVE (property 0x3fa, table 311, and its MY MENU
 *     copy), the I.Q. page's graphical H/S screen: the same keys, 0x30-byte records, word 2 the text 0x623../0x631...
 *     Its rows are laid out in value order (ORDER: +4, +3.5, +3 .. -1.5, -2), so the screen steps in half steps. The
 *     graph itself is one of 49 stock images, chosen by the whole-step key each axis reads (0x3708740), so a half
 *     step draws the curve of the whole step it stands on.
 * The X-Pro3 has no separate I.Q., MY MENU or custom-setting editor list for either setting.
 *
 * The rows are restated because the boot table walk may read a list before any library code runs; stock_rows.c
 * compares key and child with the stock arrays before it adds a row. Card words repoint each header's rows and
 * records at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 6         /* extra rows per list: the six half steps */
#define LEVELS 7

extern char quickmenu_highlight_table[], quickmenu_shadow_table[], recmenu_highlight_table[], recmenu_shadow_table[];
extern const struct xpp_stock_row quickmenu_highlight_rows[], quickmenu_shadow_rows[];
extern const struct xpp_stock_record quickmenu_highlight_resources[], quickmenu_shadow_resources[];
extern const struct xpp_stock_row recmenu_highlight_rows[], recmenu_shadow_rows[];
extern const struct xpp_stock_record recmenu_highlight_resources[], recmenu_shadow_resources[];

#define LEVEL_ROWS { {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {XPP_STOCK_ROW_END, 0} }

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_highlight_quick_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_highlight_quick_records[LEVELS + EXTRA];
struct xpp_stock_row xpp_stock_shadow_quick_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_shadow_quick_records[LEVELS + EXTRA];
struct xpp_stock_row xpp_stock_highlight_curve_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_highlight_curve_records[LEVELS + EXTRA];
struct xpp_stock_row xpp_stock_shadow_curve_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_shadow_curve_records[LEVELS + EXTRA];

static const char *const highlight_quick_headers[] = { quickmenu_highlight_table, 0 };
static const char *const shadow_quick_headers[] = { quickmenu_shadow_table, 0 };
static const char *const highlight_curve_headers[] = { recmenu_highlight_table, 0 };
static const char *const shadow_curve_headers[] = { recmenu_shadow_table, 0 };

/* TONE CURVE's rows in value order: layout indices 0..6 are the stock keys (+4..-2), 7..12 tone-steps' keys 10..15
 * (+3.5, +2.5, +1.5, +0.5, -0.5, -1.5). */
static const unsigned char curve_order[LEVELS + EXTRA] = { 0, 7, 1, 8, 2, 9, 3, 10, 4, 11, 5, 12, 6 };

#define TONE_LISTS(axis) { \
    { quickmenu_##axis##_rows, quickmenu_##axis##_resources, LEVELS, EXTRA, \
      xpp_stock_##axis##_quick_rows, xpp_stock_##axis##_quick_records, axis##_quick_headers, \
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 }, \
    { recmenu_##axis##_rows, recmenu_##axis##_resources, LEVELS, EXTRA, \
      xpp_stock_##axis##_curve_rows, xpp_stock_##axis##_curve_records, axis##_curve_headers, \
      .text_word = 2, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = -1, .order = curve_order }, \
}

static const struct xpp_stock_list highlight_lists[] = TONE_LISTS(highlight);
static const struct xpp_stock_list shadow_lists[] = TONE_LISTS(shadow);

XPP_STOCK_BINDING(highlight_tone, XP4_TONE_HIGHLIGHT_PROPERTY, highlight_lists);
XPP_STOCK_BINDING(shadow_tone, XP4_TONE_SHADOW_PROPERTY, shadow_lists);

#define TONE_WORDS(axis) \
    FM_HOOK_WORD((unsigned int)quickmenu_##axis##_table + XPP_MENU_ROWS_OFFSET, xpp_stock_##axis##_quick_rows, quickmenu_##axis##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)quickmenu_##axis##_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_##axis##_quick_records, quickmenu_##axis##_resources, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)recmenu_##axis##_table + XPP_MENU_ROWS_OFFSET, xpp_stock_##axis##_curve_rows, recmenu_##axis##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)recmenu_##axis##_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_##axis##_curve_records, recmenu_##axis##_resources, FM_PHASE_STARTUP)

TONE_WORDS(highlight);
TONE_WORDS(shadow);

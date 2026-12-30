/* X-T30 II 2.04 property 0x409. Headers 360/224 (I.Q./My Menu), 22 (Fn)
 * and 145 (Q) all start with stock key 0x17. Keep it before PROVIA and
 * append the three added films after SEPIA. The movie list is 0x40c. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 13       /* extra rows per list: the 3 added films and the 10 card films (no_cards.c hides the card rows) */

extern char fn_fsim_acros_table[], fn_fsim_mono_table[], fn_fsim_table[], quickmenu_fsim_table[], recmenu_fsim_acros_table[], recmenu_fsim_alt_table[], recmenu_fsim_mono_table[], recmenu_fsim_table[];
extern const struct xpp_stock_row recmenu_fsim_rows[], fn_fsim_rows[], quickmenu_fsim_rows[];
extern const struct xpp_stock_record recmenu_fsim_resources[], fn_fsim_resources[], quickmenu_fsim_resources[];

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_film_menu_rows[13 + EXTRA + 1] = {
    { 0x17, 0 }, { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 }, { 0x10, 0 }, { 0x11, 0 }, { 0x12, (unsigned int)recmenu_fsim_acros_table }, { 0x7, (unsigned int)recmenu_fsim_mono_table }, { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 } };
struct xpp_stock_row xpp_stock_film_fn_rows[13 + EXTRA + 1] = {
    { 0x17, 0 }, { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 }, { 0x10, 0 }, { 0x11, 0 }, { 0x12, (unsigned int)fn_fsim_acros_table }, { 0x7, (unsigned int)fn_fsim_mono_table }, { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 } };
struct xpp_stock_row xpp_stock_film_quick_rows[19 + EXTRA + 1] = {
    { 0x17, 0 }, { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 }, { 0x10, 0 }, { 0x11, 0 }, { 0x13, 0 }, { 0x15, 0 }, { 0x14, 0 }, { 0x16, 0 }, { 0x8, 0 }, { 0xa, 0 }, { 0x9, 0 }, { 0xb, 0 }, { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 } };
struct xpp_stock_record xpp_stock_film_menu_records[13 + EXTRA];
struct xpp_stock_record xpp_stock_film_fn_records[13 + EXTRA];
struct xpp_stock_record xpp_stock_film_quick_records[19 + EXTRA];

static const char *const menu_headers[] = { recmenu_fsim_table, recmenu_fsim_alt_table, 0 };
static const char *const fn_headers[] = { fn_fsim_table, 0 };
static const char *const quick_headers[] = { quickmenu_fsim_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_fsim_rows, recmenu_fsim_resources, 13, EXTRA,
      xpp_stock_film_menu_rows, xpp_stock_film_menu_records, menu_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = 1 },
    { fn_fsim_rows, fn_fsim_resources, 13, EXTRA,
      xpp_stock_film_fn_rows, xpp_stock_film_fn_records, fn_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = -1 },
    { quickmenu_fsim_rows, quickmenu_fsim_resources, 19, EXTRA,
      xpp_stock_film_quick_rows, xpp_stock_film_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
};

XPP_STOCK_BINDING(film_simulation, 0x409, lists);

FM_HOOK_WORD((unsigned int)recmenu_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_menu_rows, recmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_menu_records, recmenu_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_menu_rows, recmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_menu_records, recmenu_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_fn_rows, fn_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_fn_records, fn_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_quick_rows, quickmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_quick_records, quickmenu_fsim_resources, FM_PHASE_STARTUP);

/* X-Pro3 2.00: FILM SIMULATION (property 0x3d4) as a stock option list for lib/menu-stock-choices, as film-xt3 is for
 * the X-T3 5.11. Restated from the stock image (tables read at settled REC on the emulator):
 * - I.Q. picker: header 0x13cd540 (table 303) and alternate header 0x13cd560 (table 194) share rows 0x13ccd50 (11 rows:
 *   0 3 1 e d c f 10 11 7 5; key 0x11 opens the ACROS filters 0x13ccc10, property 0x3d5; key 7 the MONOCHROME filters
 *   0x13cd240, property 0x3d6) and 0x30-byte records 0x13ccdb0.
 * - Fn chooser: header 0x13a7d40 (table 15), rows 0x13a7488 (the same keys; children 0x13a7468 and 0x13a7978),
 *   records 0x13a74e8.
 * - Q list: header 0x13bcee0 (table 126), rows 0x13bc6e0 (17 flat keys: 0 3 1 e d c f 10 12 14 13 15 8 a 9 b 5, the
 *   filters inline), records 0x13bc770.
 * The library compares these with the stock arrays before it adds a row. The extra rows follow the stock rows (after
 * SEPIA), as on the X-T3; the custom-setting editor and the bracket pickers stay stock. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 27        /* extra rows per list: the 17 added films (lib/films/picker/xpro3-200-xp4: film-sims' nine, KO's film sims'
                           eight, shown while their mods have registered them), then the ten card films (hidden) */

extern char fn_fsim_acros_table[], fn_fsim_mono_table[], fn_fsim_table[], quickmenu_fsim_table[], recmenu_fsim_acros_table[], recmenu_fsim_alt_table[], recmenu_fsim_mono_table[], recmenu_fsim_table[];
extern const struct xpp_stock_row recmenu_fsim_rows[], fn_fsim_rows[], quickmenu_fsim_rows[];
extern const struct xpp_stock_record recmenu_fsim_resources[], fn_fsim_resources[], quickmenu_fsim_resources[];

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_film_menu_rows[11 + EXTRA + 1] = {
    { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 }, { 0x10, 0 }, { 0x11, (unsigned int)recmenu_fsim_acros_table }, { 0x7, (unsigned int)recmenu_fsim_mono_table }, { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 } };
struct xpp_stock_row xpp_stock_film_fn_rows[11 + EXTRA + 1] = {
    { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 }, { 0x10, 0 }, { 0x11, (unsigned int)fn_fsim_acros_table }, { 0x7, (unsigned int)fn_fsim_mono_table }, { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 } };
struct xpp_stock_row xpp_stock_film_quick_rows[17 + EXTRA + 1] = {
    { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 }, { 0x10, 0 }, { 0x12, 0 }, { 0x14, 0 }, { 0x13, 0 }, { 0x15, 0 }, { 0x8, 0 }, { 0xa, 0 }, { 0x9, 0 }, { 0xb, 0 }, { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 } };
struct xpp_stock_record xpp_stock_film_menu_records[11 + EXTRA];
struct xpp_stock_record xpp_stock_film_fn_records[11 + EXTRA];
struct xpp_stock_record xpp_stock_film_quick_records[17 + EXTRA];

static const char *const menu_headers[] = { recmenu_fsim_table, recmenu_fsim_alt_table, 0 };
static const char *const fn_headers[] = { fn_fsim_table, 0 };
static const char *const quick_headers[] = { quickmenu_fsim_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_fsim_rows, recmenu_fsim_resources, 11, EXTRA,
      xpp_stock_film_menu_rows, xpp_stock_film_menu_records, menu_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = 1 },
    { fn_fsim_rows, fn_fsim_resources, 11, EXTRA,
      xpp_stock_film_fn_rows, xpp_stock_film_fn_records, fn_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = -1 },
    { quickmenu_fsim_rows, quickmenu_fsim_resources, 17, EXTRA,
      xpp_stock_film_quick_rows, xpp_stock_film_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
};

XPP_STOCK_BINDING(film_simulation, 0x3d4, lists);

FM_HOOK_WORD((unsigned int)recmenu_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_menu_rows, recmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_menu_records, recmenu_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_menu_rows, recmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_menu_records, recmenu_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_fn_rows, fn_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_fn_records, fn_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_quick_rows, quickmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_quick_records, quickmenu_fsim_resources, FM_PHASE_STARTUP);

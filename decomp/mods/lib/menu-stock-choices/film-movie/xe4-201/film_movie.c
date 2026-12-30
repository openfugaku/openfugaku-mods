/* X-E4 2.01: MOVIE SETTING > FILM SIMULATION (UI_SETP_FILM_SIM_MOVIE 0x430) as a stock
 * option list for lib/menu-stock-choices. The stock rows of the MOVIE picker (and its
 * alternate header), the movie Fn chooser (and its alternate header) and the movie Q list
 * are restated, children included, with room for the extra rows. The library compares them
 * with the stock arrays before it adds a row. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 14        /* extra rows per list: the four added films and ten card-film slots */

extern char fn_fsim_acros_movie_table[], fn_fsim_mono_movie_table[];
extern char fn_fsim_movie_table[], fn_fsim_movie_alt_table[];
extern char quickmenu_fsim_movie_table[];
extern char recmenu_fsim_acros_movie_table[], recmenu_fsim_mono_movie_table[];
extern char recmenu_fsim_movie_table[], recmenu_fsim_movie_alt_table[];
extern const struct xpp_stock_row recmenu_fsim_movie_rows[], fn_fsim_movie_rows[], quickmenu_fsim_movie_rows[];
extern const struct xpp_stock_record recmenu_fsim_movie_resources[], fn_fsim_movie_resources[], quickmenu_fsim_movie_resources[];

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_film_movie_menu_rows[12 + EXTRA + 1] = {
    { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 },
    { 0x10, 0 }, { 0x11, 0 }, { 0x12, (unsigned int)recmenu_fsim_acros_movie_table },
    { 0x7, (unsigned int)recmenu_fsim_mono_movie_table },
    { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 }
};
struct xpp_stock_row xpp_stock_film_movie_fn_rows[12 + EXTRA + 1] = {
    { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 },
    { 0x10, 0 }, { 0x11, 0 }, { 0x12, (unsigned int)fn_fsim_acros_movie_table },
    { 0x7, (unsigned int)fn_fsim_mono_movie_table },
    { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 }
};
struct xpp_stock_row xpp_stock_film_movie_quick_rows[18 + EXTRA + 1] = {
    { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 },
    { 0x10, 0 }, { 0x11, 0 }, { 0x13, 0 }, { 0x15, 0 }, { 0x14, 0 }, { 0x16, 0 },
    { 0x8, 0 }, { 0xa, 0 }, { 0x9, 0 }, { 0xb, 0 }, { 0x5, 0 }, { XPP_STOCK_ROW_END, 0 }
};
struct xpp_stock_record xpp_stock_film_movie_menu_records[12 + EXTRA];
struct xpp_stock_record xpp_stock_film_movie_fn_records[12 + EXTRA];
struct xpp_stock_record xpp_stock_film_movie_quick_records[18 + EXTRA];

static const char *const menu_headers[] = { recmenu_fsim_movie_table, recmenu_fsim_movie_alt_table, 0 };
static const char *const fn_headers[] = { fn_fsim_movie_table, fn_fsim_movie_alt_table, 0 };
static const char *const quick_headers[] = { quickmenu_fsim_movie_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_fsim_movie_rows, recmenu_fsim_movie_resources, 12, EXTRA,
      xpp_stock_film_movie_menu_rows, xpp_stock_film_movie_menu_records, menu_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = 1 },
    { fn_fsim_movie_rows, fn_fsim_movie_resources, 12, EXTRA,
      xpp_stock_film_movie_fn_rows, xpp_stock_film_movie_fn_records, fn_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = -1 },
    { quickmenu_fsim_movie_rows, quickmenu_fsim_movie_resources, 18, EXTRA,
      xpp_stock_film_movie_quick_rows, xpp_stock_film_movie_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
};

XPP_STOCK_BINDING(film_simulation_movie, 0x430, lists);

FM_HOOK_WORD((unsigned int)recmenu_fsim_movie_table + XPP_MENU_ROWS_OFFSET,
              xpp_stock_film_movie_menu_rows, recmenu_fsim_movie_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_movie_table + XPP_MENU_RESOURCES_OFFSET,
              xpp_stock_film_movie_menu_records, recmenu_fsim_movie_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_movie_alt_table + XPP_MENU_ROWS_OFFSET,
              xpp_stock_film_movie_menu_rows, recmenu_fsim_movie_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_movie_alt_table + XPP_MENU_RESOURCES_OFFSET,
              xpp_stock_film_movie_menu_records, recmenu_fsim_movie_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_movie_table + XPP_MENU_ROWS_OFFSET,
              xpp_stock_film_movie_fn_rows, fn_fsim_movie_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_movie_table + XPP_MENU_RESOURCES_OFFSET,
              xpp_stock_film_movie_fn_records, fn_fsim_movie_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_movie_alt_table + XPP_MENU_ROWS_OFFSET,
              xpp_stock_film_movie_fn_rows, fn_fsim_movie_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_movie_alt_table + XPP_MENU_RESOURCES_OFFSET,
              xpp_stock_film_movie_fn_records, fn_fsim_movie_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_movie_table + XPP_MENU_ROWS_OFFSET,
              xpp_stock_film_movie_quick_rows, quickmenu_fsim_movie_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_movie_table + XPP_MENU_RESOURCES_OFFSET,
              xpp_stock_film_movie_quick_records, quickmenu_fsim_movie_resources, FM_PHASE_STARTUP);

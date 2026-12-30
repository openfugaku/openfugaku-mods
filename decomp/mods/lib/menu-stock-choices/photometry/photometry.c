/* PHOTOMETRY (UI_SETP_PHOTOMETRYMODE 0x2d3) as a stock option list for
 * lib/menu-stock-choices on the X-T20 2.11.
 *
 * Four stock rows use keys 0..3 and child 0; key 4 remains the native aggregate availability query and key 5 is the mod's
 * extra HIGHLIGHT choice; key 6 is RAW HIGHLIGHT when linked. The stock end marker is 0x7ffffffe, child 0. The
 * two native menu headers share one row and record array. Fn and Q
 * have their own arrays. The binding replaces only the record words used for
 * that list's badge/text or icon; all other words remain copied from the
 * declared stock-like row.
 *
 * The target binds the four verified headers to the stock arrays listed below; table addresses stay out of this
 * library source. */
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

static const char *const menu_headers[] = {
    photometry_menu_table, photometry_menu_alias_table, 0
};
static const char *const fn_headers[] = { photometry_fn_table, 0 };
static const char *const quick_headers[] = { quickmenu_photometry_table, 0 };

static const struct xpp_stock_list lists[] = {
    { photometry_option_rows, photometry_option_records, STOCK, EXTRA,
      xpp_stock_photometry_menu_rows, xpp_stock_photometry_menu_records, menu_headers,
      .text_word = 2, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = 1 },
                                                                    /* list label and badge */
    { photometry_fn_rows, photometry_fn_records, STOCK, EXTRA,
      xpp_stock_photometry_fn_rows, xpp_stock_photometry_fn_records, fn_headers,
      .text_word = 2, .second_word = -1, .icon_word = 4, .tile_word = -1, .badge_word = -1 },
                                                                    /* row label and icon */
    { photometry_q_rows, photometry_q_records, STOCK, EXTRA,
      xpp_stock_photometry_q_rows, xpp_stock_photometry_q_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
                                                                    /* Q tile icon */
};

XPP_STOCK_BINDING(photometry, 0x2d3, lists);

FM_HOOK_WORD((unsigned int)photometry_menu_table + 0x10,
              xpp_stock_photometry_menu_rows, photometry_option_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_menu_table + 0x14,
              xpp_stock_photometry_menu_records, photometry_option_records, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_menu_alias_table + 0x10,
              xpp_stock_photometry_menu_rows, photometry_option_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_menu_alias_table + 0x14,
              xpp_stock_photometry_menu_records, photometry_option_records, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_fn_table + 0x10,
              xpp_stock_photometry_fn_rows, photometry_fn_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)photometry_fn_table + 0x14,
              xpp_stock_photometry_fn_records, photometry_fn_records, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_photometry_table + 0x10,
              xpp_stock_photometry_q_rows, photometry_q_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_photometry_table + 0x14,
              xpp_stock_photometry_q_records, photometry_q_records, FM_PHASE_STARTUP);

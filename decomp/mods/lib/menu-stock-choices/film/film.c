/* FILM SIMULATION (UI_SETP_FILM_SIM) stock option lists on X-T20 2.11,
 * X-T2 4.41 and X-E3 1.32 (../README.md).
 *
 * Four headers show the current film's values and are bound here:
 *   RECMENU_FSIM_TBL (the I.Q. page) and its MY MENU alias share one row and record
 *     array: 9 rows; ACROS (key 0xf) and MONOCHROME (7) open their filter tables (children,
 *     properties 0x20f/0x210 on X-E3). Word 0 is the title, 1 the list-column badge,
 *     2 the name, 3 the description, and 4 the 36x36 picker icon;
 *   FUNCTION_FSIM_TBL (the Fn chooser): the same 9 keys with its own filter children;
 *     words 0 title, 2 name, 3 description, 4 picker icon;
 *   QUICKMENU_FSIM_TBL (the Q list): 15 flat keys (the filters inline); word 0 is the title
 *     and word 4 the 80x48 tile icon.
 * The separate CSAVE_FSIM_TBL writes native slot values and uses its stock rows. The ACROS
 * and MONOCHROME rows' records hold only the title; their filter tables draw the rest.
 *
 * The rows are restated, children included, because the boot table walk may read a list
 * before any library code runs; stock_rows.c compares key and child with the stock arrays
 * before it adds a row, and tests/test_stock_choices.py with the firmware. Card words
 * repoint each header's rows (+0x10) and records (+0x14) at the copies. Stock keys run to
 * 0x13; 0x16 and 0x17 are the UI film enum's sentinels, so extra keys start above them. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#include "film_xt20.h"

#define EXTRA (XT20_FILM_COUNT + XT20_FILM_CARDS)
#define PICKER 9        /* the I.Q. and Fn lists */
#define QUICK 15
#ifndef XPP_FILM_QUICK_TILE_WORD
#define XPP_FILM_QUICK_TILE_WORD 4
#endif

extern char recmenu_fsim_table[], recmenu_fsim_alt_table[], fn_fsim_table[], quickmenu_fsim_table[];
extern char recmenu_fsim_acros_table[], recmenu_fsim_mono_table[], fn_fsim_acros_table[], fn_fsim_mono_table[];
extern const struct xpp_stock_row recmenu_fsim_rows[], fn_fsim_rows[], quickmenu_fsim_rows[];
extern const struct xpp_stock_record recmenu_fsim_resources[], fn_fsim_resources[], quickmenu_fsim_resources[];

#define PICKER_ROWS(acros, mono) { {0, 0}, {3, 0}, {1, 0}, {0xe, 0}, {0xd, 0}, {0xc, 0}, \
    {0xf, (unsigned int)(acros)}, {7, (unsigned int)(mono)}, {5, 0}, {XPP_STOCK_ROW_END, 0} }
#define QUICK_ROWS { {0, 0}, {3, 0}, {1, 0}, {0xe, 0}, {0xd, 0}, {0xc, 0}, {0x10, 0}, {0x12, 0}, \
    {0x11, 0}, {0x13, 0}, {8, 0}, {0xa, 0}, {9, 0}, {0xb, 0}, {5, 0}, {XPP_STOCK_ROW_END, 0} }

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_film_menu_rows[PICKER + EXTRA + 1] =
    PICKER_ROWS(recmenu_fsim_acros_table, recmenu_fsim_mono_table);
struct xpp_stock_row xpp_stock_film_fn_rows[PICKER + EXTRA + 1] =
    PICKER_ROWS(fn_fsim_acros_table, fn_fsim_mono_table);
struct xpp_stock_row xpp_stock_film_quick_rows[QUICK + EXTRA + 1] = QUICK_ROWS;
struct xpp_stock_record xpp_stock_film_menu_records[PICKER + EXTRA];
struct xpp_stock_record xpp_stock_film_fn_records[PICKER + EXTRA];
struct xpp_stock_record xpp_stock_film_quick_records[QUICK + EXTRA];

static const char *const menu_headers[] = { recmenu_fsim_table, recmenu_fsim_alt_table, 0 };
static const char *const fn_headers[] = { fn_fsim_table, 0 };
static const char *const quick_headers[] = { quickmenu_fsim_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_fsim_rows, recmenu_fsim_resources, PICKER, EXTRA,
      xpp_stock_film_menu_rows, xpp_stock_film_menu_records, menu_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = 1 },
    { fn_fsim_rows, fn_fsim_resources, PICKER, EXTRA,
      xpp_stock_film_fn_rows, xpp_stock_film_fn_records, fn_headers,
      .text_word = 2, .second_word = 3, .icon_word = 4, .tile_word = -1, .badge_word = -1 },
    { quickmenu_fsim_rows, quickmenu_fsim_resources, QUICK, EXTRA,
      xpp_stock_film_quick_rows, xpp_stock_film_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1,
      .tile_word = XPP_FILM_QUICK_TILE_WORD, .badge_word = -1 },
};

#ifndef XPP_SETP_FILM_SIM
#define XPP_SETP_FILM_SIM 0x1d4     /* X-T20 UI_SETP_FILM_SIM; a target header overrides it */
#endif

#ifdef XPP_FILM_STOCK_EDITOR
#include "xpp_menu_stock_custom_editor.h"

int xpp_film_stock_context(void)
{
    return xpp_menu_stock_custom_editor();
}
#define FILM_STOCK_ONLY xpp_menu_stock_custom_editor
#else
#define FILM_STOCK_ONLY 0
#endif

extern const char *FM_filmEncodeChoice(unsigned int key) __attribute__((weak));
extern unsigned int FM_filmDecodeStillChoice(const char *name) __attribute__((weak));
XPP_STOCK_BINDING(film_simulation, XPP_SETP_FILM_SIM, lists,
                  .encode_choice = FM_filmEncodeChoice, .decode_choice = FM_filmDecodeStillChoice,
                  .stock_only = FILM_STOCK_ONLY);

FM_HOOK_WORD((unsigned int)recmenu_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_menu_rows, recmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_menu_records, recmenu_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_menu_rows, recmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_fsim_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_menu_records, recmenu_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_fn_rows, fn_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)fn_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_fn_records, fn_fsim_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_table + XPP_MENU_ROWS_OFFSET, xpp_stock_film_quick_rows, quickmenu_fsim_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_fsim_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_film_quick_records, quickmenu_fsim_resources, FM_PHASE_STARTUP);

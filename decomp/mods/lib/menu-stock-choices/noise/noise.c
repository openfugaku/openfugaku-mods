/* HIGH ISO NOISE REDUCTION as a stock option list on X-T20 2.11 and X-E3 1.32
 * (UI_SETP_NR 0x1ae and 0x1e7 respectively).
 *
 * The I.Q. and My Menu headers share nine rows and their records. Record words
 * 1 and 2 carry list and popup text. The Q list uses the same keys and has an
 * 80x48 tile icon at word 4. The records retain the target's native resource IDs.
 * The custom-setting editor has a separate nine-row table for its native bank.
 * X-E3 leaves its reads, writes, and checkpoints to stock while that editor is
 * active. Stock keys are 0..8, with +4 shown first. Key 9 queries aggregate
 * availability, so the extras start at 10.
 *
 * The rows are restated because the boot table walk may read a list before any library code
 * runs; stock_rows.c compares key and child with the stock arrays before it adds a row, and
 * tests/test_stock_choices.py with the firmware. Card words repoint each header's rows
 * (+0x10) and records (+0x14) at the copies. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define EXTRA 8         /* extra rows per list */
#define LEVELS 9

extern char recmenu_nr_table[], recmenu_nr_alt_table[], quickmenu_nr_table[];
extern const struct xpp_stock_row recmenu_nr_rows[], quickmenu_nr_rows[];
extern const struct xpp_stock_record recmenu_nr_resources[], quickmenu_nr_resources[];

#define LEVEL_ROWS { {8, 0}, {7, 0}, {6, 0}, {5, 0}, {4, 0}, {3, 0}, {2, 0}, {1, 0}, {0, 0}, \
    {XPP_STOCK_ROW_END, 0} }

/* Global: an audit's stock_reads may name them (stock reads the copies). */
struct xpp_stock_row xpp_stock_noise_menu_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_row xpp_stock_noise_quick_rows[LEVELS + EXTRA + 1] = LEVEL_ROWS;
struct xpp_stock_record xpp_stock_noise_menu_records[LEVELS + EXTRA];
struct xpp_stock_record xpp_stock_noise_quick_records[LEVELS + EXTRA];

static const char *const menu_headers[] = { recmenu_nr_table, recmenu_nr_alt_table, 0 };
static const char *const quick_headers[] = { quickmenu_nr_table, 0 };

static const struct xpp_stock_list lists[] = {
    { recmenu_nr_rows, recmenu_nr_resources, LEVELS, EXTRA,
      xpp_stock_noise_menu_rows, xpp_stock_noise_menu_records, menu_headers,
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = -1 },
    { quickmenu_nr_rows, quickmenu_nr_resources, LEVELS, EXTRA,
      xpp_stock_noise_quick_rows, xpp_stock_noise_quick_records, quick_headers,
      .text_word = -1, .second_word = -1, .icon_word = -1, .tile_word = 4, .badge_word = -1 },
};

#ifndef XPP_SETP_NR
#define XPP_SETP_NR 0x1ae     /* X-T20 UI_SETP_NR; a target header overrides it */
#endif

#ifdef XPP_STOCK_CUSTOM_EDITOR
#include "xpp_menu_stock_custom_editor.h"
#define NR_STOCK_ONLY xpp_menu_stock_custom_editor
#else
#define NR_STOCK_ONLY 0
#endif

XPP_STOCK_BINDING(noise_reduction, XPP_SETP_NR, lists, .stock_only = NR_STOCK_ONLY);

FM_HOOK_WORD((unsigned int)recmenu_nr_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_menu_rows, recmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_menu_records, recmenu_nr_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_alt_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_menu_rows, recmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_nr_alt_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_menu_records, recmenu_nr_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_nr_table + XPP_MENU_ROWS_OFFSET, xpp_stock_noise_quick_rows, quickmenu_nr_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quickmenu_nr_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_noise_quick_records, quickmenu_nr_resources, FM_PHASE_STARTUP);

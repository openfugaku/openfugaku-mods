/* X-Pro3 2.00: the rear dial's COMMAND DIAL SETTING list (SET UP > BUTTON/DIAL SETTING) as a stock option list for
 * lib/menu-stock-choices, for dial.c. Restated from
 * the stock image (registered xpro3-200 DAT):
 * - rear dial, property 0x2ec: header 0x13eed60 (table 0x2c0), rows 0x13eec10, records 0x13eec40.
 * The list has five keys, 0 S.S., 1 aperture, 2 exposure compensation (an icon in the value word), 3 ISO, 4 NONE, and
 * 48-byte records: word 0 the list's title, word 1 the value, word 2 the value's help line. The front dial's lists
 * (0x2e7 header 0x13eead8 with only S.S. and aperture; 0x2e8 header 0x13ee8a0; 0x2e9 header 0x13eea10) are not
 * bound (dial.c). */
#include "x70mod.h"

#include "xpp_menu_stock.h"

#define EXTRA 1         /* ASPECT RATIO (dial.c) */

extern char setup_dial_rear_table[];
extern const struct xpp_stock_row setup_dial_rear_rows[];
extern const struct xpp_stock_record setup_dial_rear_resources[];

struct xpp_stock_row xpp_stock_dial_rear_rows[5 + EXTRA + 1] = {
    { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 0 }, { XPP_STOCK_ROW_END, 0 },
};
struct xpp_stock_record xpp_stock_dial_rear_records[5 + EXTRA];

static const char *const dial_rear_headers[] = { setup_dial_rear_table, 0 };
static const struct xpp_stock_list dial_rear_lists[] = {
    { setup_dial_rear_rows, setup_dial_rear_resources, 5, EXTRA, xpp_stock_dial_rear_rows,
      xpp_stock_dial_rear_records, dial_rear_headers, .text_word = 1, .second_word = 2, .icon_word = -1,
      .tile_word = -1, .badge_word = -1 },
};
XPP_STOCK_BINDING(rear_command_dial, 0x2ec, dial_rear_lists);

FM_HOOK_WORD((unsigned int)setup_dial_rear_table + XPP_MENU_ROWS_OFFSET, xpp_stock_dial_rear_rows,
              setup_dial_rear_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_dial_rear_table + XPP_MENU_RESOURCES_OFFSET, xpp_stock_dial_rear_records,
              setup_dial_rear_resources, FM_PHASE_STARTUP);

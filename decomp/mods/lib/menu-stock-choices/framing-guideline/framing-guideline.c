/* FRAMING GUIDELINE (UI_SETP_OSD_FRAME) on the X-T20 and X-E3.
 * SCREEN SET-UP and MY MENU share the same three stock rows and records; the
 * stock-choice engine appends the six framing guides to both tables. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define STOCK 3
#define EXTRA 6
#define FRAMING_ROWS { {0, 0}, {3, 0}, {1, 0}, {XPP_STOCK_ROW_END, 0} }

extern char setup_osd_frame_table[], mymenu_osd_frame_table[];
extern const struct xpp_stock_row setup_osd_frame_rows[];
extern const struct xpp_stock_record setup_osd_frame_resources[];

/* The stock rows are restated because menu_table_boot_walk can read them
 * before lib/menu's first hook. */
struct xpp_stock_row xpp_stock_framing_guideline_rows[STOCK + EXTRA + 1] = FRAMING_ROWS;
struct xpp_stock_record xpp_stock_framing_guideline_records[STOCK + EXTRA];

static const char *const framing_headers[] = {
    setup_osd_frame_table, mymenu_osd_frame_table, 0
};

static const struct xpp_stock_list lists[] = {
    { setup_osd_frame_rows, setup_osd_frame_resources, STOCK, EXTRA,
      xpp_stock_framing_guideline_rows, xpp_stock_framing_guideline_records,
      framing_headers, .text_word = 2, .second_word = -1, .icon_word = 1,
      .tile_word = -1, .badge_word = -1 },
};

XPP_STOCK_BINDING(framing_guideline, XPP_SETP_OSD_FRAME, lists);

FM_HOOK_WORD((unsigned int)setup_osd_frame_table + XPP_MENU_ROWS_OFFSET,
              xpp_stock_framing_guideline_rows, setup_osd_frame_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_osd_frame_table + XPP_MENU_RESOURCES_OFFSET,
              xpp_stock_framing_guideline_records, setup_osd_frame_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)mymenu_osd_frame_table + XPP_MENU_ROWS_OFFSET,
              xpp_stock_framing_guideline_rows, setup_osd_frame_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)mymenu_osd_frame_table + XPP_MENU_RESOURCES_OFFSET,
              xpp_stock_framing_guideline_records, setup_osd_frame_resources, FM_PHASE_STARTUP);

/* X-T20 2.11 standard REC Dynamic Range glyph. decomp/mods/d-range-priority/README.md
 * records the native packet family; the stock painter retains its visibility policy. */
#include "x70mod.h"
#include "../../include/fm_stock_display.h"
#include "../../include/fm_stock_display_range.h"
#include "fm_xt20_status.h"

extern volatile unsigned char ui_mode, menu_open;
extern volatile unsigned short osd_current_screen;
extern unsigned int osd_element_shown(unsigned int element);

enum {
    REC = 3, STANDARD_LCD = 0x2b,
    DR100 = 0xff0000afu, DR400 = 0xff0000b1u,
    RANGE_ELEMENT = 0xc, RESOURCE_WORD = 1, TYPE_WORD = 3, ICON_OBJECT = 7,
    X = 8, Y = 9, OFFSET_X = 10, OFFSET_Y = 11, WIDTH = 12, HEIGHT = 13,
};

static X70_SHARED volatile unsigned int shown;
void FM_StockDisplay_showRangePriority(bool on) { shown = on; }

unsigned int FM_Xt20_recRangeIcon(void)
{
    if (shown && (osd_element_shown(RANGE_ELEMENT) & 0xff) == 1)
        return FM_Xt20_rangePriorityArtwork();
    return 0;
}

static void FM_StockDisplay_rangeBadge(void *data, const struct FM_StockDisplayChain *next)
{
    const unsigned int *words = data;
    const short *fields = data;
    unsigned int resource = words[RESOURCE_WORD];
    if (resource >= DR100 && resource <= DR400 && ui_mode == REC && !menu_open &&
        osd_current_screen == STANDARD_LCD && shown &&
        words[TYPE_WORD] == ICON_OBJECT && fields[X] + fields[OFFSET_X] == 682 &&
        fields[Y] + fields[OFFSET_Y] == 240 && fields[WIDTH] == 36 && fields[HEIGHT] == 36) {
        /* The status block draws the replacement, including in native AUTO. */
        return;
    }
    FM_StockDisplay_next(data, next);
}
FM_STOCK_DISPLAY_FILTER(225, FM_StockDisplay_rangeBadge);

/* X-Processor 4: a stock icon of the shooting display as another icon (fm_stock_display_rec_icon.h). A UILIB part is
 * the 0x54-byte record stock.c describes; an icon part is of kind 0xb. */
#include "../include/fm_stock_display_rec_icon.h"

enum { PART_WORDS = 0x54 / 4, PART_RESOURCE = 0x04 / 4, PART_KIND = 0x0c / 4, KIND_ICON = 0xb, UI_MODE_REC = 3,
       PART_X = 0x10 / 2, PART_WIDTH = 0x18 / 2 };        /* halfwords */
#define ICON_TAG 0xff000000u
#define ICON_MASK 0xfffff000u

extern volatile unsigned char ui_mode;
extern volatile unsigned char menu_open[];      /* stock: nonzero while a menu or the Q menu is up */

uint32_t FM_StockDisplay_recIcon(const void *packet)
{
    const uint32_t *part = packet;
    if ((part[PART_KIND] & 0xffu) != KIND_ICON || (part[PART_RESOURCE] & ICON_MASK) != ICON_TAG) return 0;
    return ui_mode == UI_MODE_REC && !menu_open[0] ? part[PART_RESOURCE] : 0;
}

/* The copy lives in this frame only while the substituted icon draws, never under another part's draw. `width` 0 keeps
 * the part's box. */
void __attribute__((noinline)) FM_StockDisplay_nextIconWithin(const void *packet, const struct FM_StockDisplayChain *next,
                                                              uint32_t icon, int left, unsigned int width)
{
    const uint32_t *from = packet;
    union { uint32_t word[PART_WORDS]; int16_t half[PART_WORDS * 2]; } part;
    unsigned int at;
    for (at = 0; at < PART_WORDS; ++at) part.word[at] = from[at];
    part.word[PART_RESOURCE] = icon;
    if (width) {
        part.half[PART_X] += left;
        part.half[PART_WIDTH] = width;
    }
    FM_StockDisplay_next(&part, next);
}

void FM_StockDisplay_nextIcon(const void *packet, const struct FM_StockDisplayChain *next, uint32_t icon)
{
    FM_StockDisplay_nextIconWithin(packet, next, icon, 0, 0);
}

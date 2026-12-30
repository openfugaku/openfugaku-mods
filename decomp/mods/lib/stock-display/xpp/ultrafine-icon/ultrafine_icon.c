/* X-T20 2.11's standard REC IMAGE QUALITY packet. FINE and the JPEG part
 * of FINE+RAW use the same native object, with the RAW label drawn separately.
 * See lib/encoder/xpp/ultrafine/output-boundary.md for the checked native packet. */
#include "x70mod.h"
#include "../../include/fm_stock_display.h"
#include "../../include/fm_stock_display_ultrafine.h"
#include "../../include/target/fm_ultrafine_artwork.h"

extern volatile unsigned char ui_mode, menu_open;
extern volatile unsigned short osd_current_screen;

enum {
    REC = 3,
    STANDARD_LCD = 0x2b,
    FINE_ICON = 0xff000189u,
    OBJECT_BYTES = 0x54,
    RESOURCE_WORD = 1,
    TYPE_WORD = 3,
    ICON_OBJECT = 7,
    X = 8, Y = 9, OFFSET_X = 10, OFFSET_Y = 11, WIDTH = 12, HEIGHT = 13,
};

/* Asked on stock's display task. */
X70_SHARED static bool (*volatile taking_ultrafine)(void);

void FM_StockDisplay_markUltrafine(bool (*taking)(void), bool (*playing)(void))
{
    (void)playing;
    taking_ultrafine = taking;
}

static void __attribute__((noinline)) draw_ultrafine(const void *source,
                                                   const struct FM_StockDisplayChain *next)
{
    unsigned int object[OBJECT_BYTES / 4];
    const unsigned int *original = source;
    unsigned int i;
    for (i = 0; i < OBJECT_BYTES / 4; ++i)
        object[i] = original[i];
    object[RESOURCE_WORD] = FM_UltrafineRows_recordingIcon();
    FM_StockDisplay_next(object, next);
}

static void FM_StockDisplay_ultrafineIcon(void *data, const struct FM_StockDisplayChain *next)
{
    const unsigned int *words = data;
    const short *fields = data;
    if (ui_mode == REC && !menu_open && osd_current_screen == STANDARD_LCD &&
        words[RESOURCE_WORD] == FINE_ICON && words[TYPE_WORD] == ICON_OBJECT &&
        fields[X] + fields[OFFSET_X] == 604 && fields[Y] + fields[OFFSET_Y] == 7 &&
        fields[WIDTH] == 24 && fields[HEIGHT] == 36 && taking_ultrafine && taking_ultrafine()) {
        draw_ultrafine(data, next);
        return;
    }
    FM_StockDisplay_next(data, next);
}
FM_STOCK_DISPLAY_FILTER(225, FM_StockDisplay_ultrafineIcon);

#ifndef FM_STOCK_DISPLAY_FRAMING_H
#define FM_STOCK_DISPLAY_FRAMING_H

/* The saved picture's frame over stock's live view: what is drawn outside it and the guide
 * inside it, beneath the shooting information and in place of stock's own guide. The body asks
 * at each draw of the display; while no feature answers, stock draws as it always does. */
#include "fm_event.h"
#include <stdbool.h>
#include <stdint.h>

enum FM_StockDisplayOutside {
    FM_STOCK_DISPLAY_OUTSIDE_BLACK,
    FM_STOCK_DISPLAY_OUTSIDE_DIM,
    FM_STOCK_DISPLAY_OUTSIDE_LINE, /* a white edge on the picture, and nothing outside it */
};

enum FM_StockDisplayGuide {
    FM_STOCK_DISPLAY_GUIDE_NONE = -1,
    FM_STOCK_DISPLAY_GUIDE_STOCK, /* the one stock is set to */
    FM_STOCK_DISPLAY_GUIDE_GRID_9,
    FM_STOCK_DISPLAY_GUIDE_GRID_24,
    FM_STOCK_DISPLAY_GUIDE_HD_FRAMING,
    FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO,
    FM_STOCK_DISPLAY_GUIDE_SPIRAL_BOTTOM_LEFT,
    FM_STOCK_DISPLAY_GUIDE_SPIRAL_BOTTOM_RIGHT,
    FM_STOCK_DISPLAY_GUIDE_SPIRAL_TOP_LEFT,
    FM_STOCK_DISPLAY_GUIDE_SPIRAL_TOP_RIGHT,
    FM_STOCK_DISPLAY_GUIDE_DYNAMIC_SYMMETRY,
};

struct FM_StockDisplayFraming {
    bool framed;     /* a feature chooses the proportion or what is outside it */
    bool guided;     /* a feature chooses the guide */
    bool previewing; /* an open picker shows a value that is not applied yet */
    bool guide_held; /* show the guide while the display's own guide switch is off */
    int8_t guide;
    uint8_t outside;
    uint16_t aspect_width, aspect_height;
    uint16_t photo_width, photo_height; /* the largest picture at that proportion, in pixels */
    uint16_t stretch;                   /* the anamorphic stretch of the live view, in hundredths */
};

struct FM_StockDisplayFramingQuery {
    struct FM_StockDisplayFraming *framing;
    bool picker; /* for the screen behind a picker, with the values it previews */
};
FM_EVENT(FM_StockDisplayFramingQuery, FM_EVENT_TASK, "the task drawing stock's display", 0, 0);

struct FM_StockDisplayFraming FM_StockDisplay_framing(bool picker);

/* Draw it now, beneath a menu stock lays over live view: the owner of the menu's drawing calls
 * this before each pass, where the body's display cannot do it by itself (EXR II's Quick Menu). */
void FM_StockDisplayFraming_beneathMenu(void);

/* A display's canvas: 720x480 of square pixels, or the 640x480 one the rear screen shows 9/8 as wide. */
enum { FM_STOCK_DISPLAY_CANVAS_HEIGHT = 480, FM_STOCK_DISPLAY_CANVAS_WIDE = 720, FM_STOCK_DISPLAY_CANVAS_NARROW = 640 };
struct FM_StockDisplayArea { int left, top, width, height; };

/* The framed picture fitted and centered in the canvas; false without one. */
bool FM_StockDisplayFraming_fit(const struct FM_StockDisplayFraming *framing, bool wide,
                                struct FM_StockDisplayArea *picture);

#endif

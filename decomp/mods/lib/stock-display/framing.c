/* The framing over live view: the question a body asks, and the picture's place in its canvas. */
#include "fm_stock_display_framing.h"

FM_EVENT_DEFINE(FM_StockDisplayFramingQuery);

struct FM_StockDisplayFraming FM_StockDisplay_framing(bool picker)
{
    struct FM_StockDisplayFraming framing = {
        .aspect_width = 3, .aspect_height = 2, .photo_width = 3, .photo_height = 2, .stretch = 100
    };
    FM_StockDisplayFramingQuery_emit(&(struct FM_StockDisplayFramingQuery){&framing, picker});
    return framing;
}

bool FM_StockDisplayFraming_fit(const struct FM_StockDisplayFraming *framing, bool wide,
                                struct FM_StockDisplayArea *picture)
{
    const unsigned int canvas = wide ? FM_STOCK_DISPLAY_CANVAS_WIDE : FM_STOCK_DISPLAY_CANVAS_NARROW;
    /* Photo sides are below 2^13 and the stretch is at most 2x: the products fit 32 bits. */
    const uint32_t width = framing->photo_width * (framing->stretch > 100 ? framing->stretch : 100u);
    const uint32_t height = framing->photo_height * 100u;
    uint32_t fitted_width, fitted_height;
    if (!width || !height) return false;
    if (width * FM_STOCK_DISPLAY_CANVAS_HEIGHT >= height * FM_STOCK_DISPLAY_CANVAS_WIDE) {
        fitted_width = FM_STOCK_DISPLAY_CANVAS_WIDE;
        fitted_height = (height * FM_STOCK_DISPLAY_CANVAS_WIDE + width / 2) / width;
    } else {
        fitted_height = FM_STOCK_DISPLAY_CANVAS_HEIGHT;
        fitted_width = (width * FM_STOCK_DISPLAY_CANVAS_HEIGHT + height / 2) / height;
    }
    if (!wide) fitted_width = (fitted_width * 8 + 4) / 9;
    if (fitted_width > canvas || fitted_height > FM_STOCK_DISPLAY_CANVAS_HEIGHT) return false;
    picture->left = (int)(canvas - fitted_width) / 2;
    picture->top = (int)(FM_STOCK_DISPLAY_CANVAS_HEIGHT - fitted_height) / 2;
    picture->width = (int)fitted_width;
    picture->height = (int)fitted_height;
    return true;
}

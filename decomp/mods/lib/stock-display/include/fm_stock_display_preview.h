#ifndef FM_STOCK_DISPLAY_PREVIEW_H
#define FM_STOCK_DISPLAY_PREVIEW_H
/* What stock's shooting display would show for a value being previewed over
 * live view, while a screen that suppresses that display draws instead (Focal
 * UI's live picker on every body). The screen emits FM_StockDisplayPreview on
 * each layout; a feature whose display items follow a previewed value (a
 * framing guide) appends them as shapes, which the screen draws over the live
 * image and under its own controls. */
#include "fm_event.h"
#include <stdint.h>

enum {
    FM_STOCK_DISPLAY_PREVIEW_BOXES = 16,
    FM_STOCK_DISPLAY_PREVIEW_STROKES = 96,
    /* Stroke coordinates are in 1/FM_STOCK_DISPLAY_PREVIEW_SUBPIXEL pixels. */
    FM_STOCK_DISPLAY_PREVIEW_SUBPIXEL = 8,
};

/* rgba: red in the low byte, then green, blue and alpha. */
struct FM_StockDisplayBox { short x, y, width, height; uint32_t rgba; };
/* Centered on the line from (x0, y0) to (x1, y1), `width` across. */
struct FM_StockDisplayStroke { short x0, y0, x1, y1, width; };

struct FM_StockDisplayShapes {
    unsigned int boxes, strokes;
    uint32_t stroke_rgba; /* every stroke's color */
    struct FM_StockDisplayBox box[FM_STOCK_DISPLAY_PREVIEW_BOXES];
    /* Room for FM_STOCK_DISPLAY_PREVIEW_STROKES strokes. The screen gives it
     * at the first stroke, through reserve, from memory that lasts until it
     * draws them; reserve returns 0 when it has none. */
    struct FM_StockDisplayStroke *stroke;
    struct FM_StockDisplayStroke *(*reserve)(void *context);
    void *context;
};

/* The screen is width by height display pixels, with square pixels. */
struct FM_StockDisplayPreview {
    unsigned int width, height;
    struct FM_StockDisplayShapes *shapes;
};
FM_EVENT(FM_StockDisplayPreview, FM_EVENT_TASK, "screen layout", 0, 0);

/* Append a box; 0 when the shapes are full. */
static inline int FM_StockDisplayShapes_box(struct FM_StockDisplayShapes *shapes, int x, int y,
                                            int width, int height, uint32_t rgba)
{
    if (width <= 0 || height <= 0 || shapes->boxes >= FM_STOCK_DISPLAY_PREVIEW_BOXES) return 0;
    shapes->box[shapes->boxes++] = (struct FM_StockDisplayBox){
        (short)x, (short)y, (short)width, (short)height, rgba};
    return 1;
}

/* Append a stroke in subpixels; 0 when the shapes are full. */
static inline int FM_StockDisplayShapes_stroke(struct FM_StockDisplayShapes *shapes, int x0, int y0,
                                               int x1, int y1, int width)
{
    if (shapes->strokes >= FM_STOCK_DISPLAY_PREVIEW_STROKES) return 0;
    if (!shapes->stroke && (!shapes->reserve || !(shapes->stroke = shapes->reserve(shapes->context))))
        return 0;
    shapes->stroke[shapes->strokes++] = (struct FM_StockDisplayStroke){
        (short)x0, (short)y0, (short)x1, (short)y1, (short)width};
    return 1;
}
#endif

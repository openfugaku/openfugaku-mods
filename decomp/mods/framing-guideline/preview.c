/* The previewed guide for a screen that suppresses stock's shooting display
 * while it previews (fm_stock_display_preview.h): the guide that display
 * draws once the choice is applied, over the same picture rectangle. */
#include "fm_features.h"
#include "fm_stock_display_framing.h"
#include "fm_stock_display_preview.h"
#include "framing_guides_drawing.h"

/* Stock's display draws guides in translucent black. */
#define GUIDE_RGBA 0x80000000u

static void add_box(void *shapes, const struct framing_guides_box *box)
{
    FM_StockDisplayShapes_box(shapes, box->x, box->y, box->width, box->height, GUIDE_RGBA);
}

static void add_stroke(void *shapes, const struct framing_guides_stroke *stroke)
{
    _Static_assert((int)FRAMING_GUIDES_SUBPIXEL == (int)FM_STOCK_DISPLAY_PREVIEW_SUBPIXEL, "stroke units");
    FM_StockDisplayShapes_stroke(shapes, stroke->x0, stroke->y0, stroke->x1, stroke->y1,
                                 stroke->width);
}

static void draw(const struct FM_StockDisplayPreview *preview)
{
    const struct framing_guides_sink sink = {add_box, add_stroke, preview->shapes};
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(true);
    const int width = (int)preview->width, height = (int)preview->height;
    struct FM_StockDisplayArea frame;
    /* Only a previewed guide: stock's display shows the committed one. */
    if (FM_FEATURE_HIDDEN() || !framing.guide_held || framing.guide <= FM_STOCK_DISPLAY_GUIDE_STOCK ||
        !FM_StockDisplayFraming_fit(&framing, true, &frame))
        return;
    preview->shapes->stroke_rgba = GUIDE_RGBA;
    (void)framing_guides_draw(&sink, framing.guide, frame.left * width / FM_STOCK_DISPLAY_CANVAS_WIDE,
                              frame.top * height / FM_STOCK_DISPLAY_CANVAS_HEIGHT,
                              frame.width * width / FM_STOCK_DISPLAY_CANVAS_WIDE,
                              frame.height * height / FM_STOCK_DISPLAY_CANVAS_HEIGHT);
}
FM_ON(FM_StockDisplayPreview, draw);

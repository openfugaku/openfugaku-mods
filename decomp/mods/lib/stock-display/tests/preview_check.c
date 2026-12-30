#include "fm_event_host.h"
#include "fm_stock_display_preview.h"

#include <assert.h>

/* A subscriber fills the box list past its end and adds strokes. */
static void draw(const struct FM_StockDisplayPreview *preview)
{
    assert(preview->width == 720 && preview->height == 480);
    for (int i = 0; i < FM_STOCK_DISPLAY_PREVIEW_BOXES; ++i)
        assert(FM_StockDisplayShapes_box(preview->shapes, i, 2 * i, 3, 4, 0x80000000u));
    assert(!FM_StockDisplayShapes_box(preview->shapes, 0, 0, 3, 4, 0x80000000u));
    assert(!FM_StockDisplayShapes_box(preview->shapes, 0, 0, 0, 4, 0x80000000u));
    preview->shapes->stroke_rgba = 0x80000000u;
    assert(FM_StockDisplayShapes_stroke(preview->shapes, 0, 8, 5760, 3840, 16));
}
FM_ON(FM_StockDisplayPreview, draw);

static struct FM_StockDisplayStroke room[FM_STOCK_DISPLAY_PREVIEW_STROKES];
static int reserved;

static struct FM_StockDisplayStroke *reserve(void *context)
{
    assert(context == &reserved);
    ++reserved;
    return room;
}

int main(void)
{
    /* Without room, a stroke is refused and boxes still append. */
    struct FM_StockDisplayShapes bare = {0};
    assert(!FM_StockDisplayShapes_stroke(&bare, 0, 0, 1, 1, 8));
    assert(FM_StockDisplayShapes_box(&bare, 0, 0, 1, 1, 0));

    struct FM_StockDisplayShapes shapes = {.reserve = reserve, .context = &reserved};
    FM_StockDisplayPreview_emit(&(struct FM_StockDisplayPreview){720, 480, &shapes});
    assert(shapes.boxes == FM_STOCK_DISPLAY_PREVIEW_BOXES && shapes.strokes == 1);
    assert(shapes.box[5].x == 5 && shapes.box[5].y == 10 && shapes.box[5].rgba == 0x80000000u);
    assert(reserved == 1 && shapes.stroke == room);
    assert(shapes.stroke[0].x1 == 5760 && shapes.stroke[0].y1 == 3840 && shapes.stroke[0].width == 16);
    for (int i = 0; i < FM_STOCK_DISPLAY_PREVIEW_STROKES - 1; ++i)
        assert(FM_StockDisplayShapes_stroke(&shapes, 0, 0, 1, 1, 8));
    assert(!FM_StockDisplayShapes_stroke(&shapes, 0, 0, 1, 1, 8));
    assert(reserved == 1);
    return 0;
}

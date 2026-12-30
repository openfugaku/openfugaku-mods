/* Live-view sample: the conversion alerts after boot, side by side in the
 * banner column's alert row, over stock's live view. */
#include "../alerts.c"
#include "../../../lib/focal/banners/banners.c"
#include "../stock_artwork_paints_x70_110.h"

void FM_FocalHost_changed(void) {}

/* Stock's framed digital focal length and wide conversion lens indicator
 * (0xff0000e7). The wide lens turns the 35 mm step into stock's framed
 * 26 mm artwork (0xff00001f), which is what the camera raises with both
 * settings on. */
#define PREVIEW_TELE_ART 0xff00001fu
#define PREVIEW_WIDE_ART 0xff0000e7u

static int raised;

/* The shooting display's own indicator objects, captured from the emulator's
 * OSD inventory (2026-11-24): the framed focal length and the wide conversion
 * lens, 36 x 36, at these screen positions in each view. */
struct stock_indicator {
    unsigned int artwork, x, y, size;
};

static const struct stock_indicator standard_indicators[] = {
    {0xff00001fu, 70, 7, 36},
    {0xff0000e7u, 142, 7, 36},
};

static const struct stock_indicator info_indicators[] = {
    {0xff00001fu, 294, 174, 36},
    {0xff0000e7u, 334, 174, 36},
};

static void stock_indicators(const struct stock_indicator *list, unsigned int count,
                             unsigned int paint_set)
{
    FOCAL_COMPONENT(StockIndicators) {
        CLAY(FOCAL_ID("viewfinder"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(720), CLAY_SIZING_FIXED(480)}},
            .backgroundColor = {0, 0, 0, 255},
        }) {
            for (unsigned int i = 0; i < count; ++i) {
                CLAY(FOCAL_IDI("indicator", i), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(list[i].size),
                                          CLAY_SIZING_FIXED(list[i].size)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                 .offset = {(float)list[i].x, (float)list[i].y}},
                }) {
                    FOCAL_VECTOR_ICON(.id = list[i].artwork, .width = list[i].size,
                                      .height = list[i].size, .paint_set = paint_set,
                                      .color = {255, 255, 255, 255});
                }
            }
        }
    }
}

/* The standard display's exact objects: white ink, black outline at 80%. */
void alerts_standard(const void *props)
{
    (void)props;
    stock_indicators(standard_indicators,
                     sizeof standard_indicators / sizeof standard_indicators[0], 0);
}

/* INFO's objects: 100 gray ink with the plate and outline hidden. */
void alerts_info(const void *props)
{
    (void)props;
    stock_indicators(info_indicators, sizeof info_indicators / sizeof info_indicators[0],
                     Focalized_stockPlacePaintSet(FOCALIZED_STOCK_PLACE_STATUS_INFO));
}

void preview(const void *opaque)
{
    (void)opaque;
    FOCAL_COMPONENT(AlertPreview) {
        CLAY(FOCAL_ID("viewfinder"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(720), CLAY_SIZING_FIXED(480)}},
            .backgroundColor = {34, 43, 45, 255},
        }) {}
        if (!raised) {
            raised = 1;
            Focalized_alertRaise("preview-tele", PREVIEW_TELE_ART);
            Focalized_alertRaise("preview-wide", PREVIEW_WIDE_ART);
        }
        Focal_Banners();
    }
}

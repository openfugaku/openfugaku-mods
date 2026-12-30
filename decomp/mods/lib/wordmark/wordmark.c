/* The FujiMod wordmark (fujimod/render_assets.py WORDMARK) as rectangles,
 * one per horizontal run of ink. One element paints them all: the runs alone
 * would fill the layout budget of a body with a small one. */
#include "fm_wordmark.h"
#include "focal_font_metrics.h"
#include "focal_layer_layout.h"
#include "focal_ui.h"
#include "wordmark.generated.h"

/* The bitmap's lowercase height, in rows. */
#define WORDMARK_X_HEIGHT_ROWS 6u

unsigned int FM_Wordmark_cell(unsigned int size)
{
    const unsigned int cell =
        (unsigned int)(FOCAL_FONT_X_HEIGHT * (float)size / WORDMARK_X_HEIGHT_ROWS + 0.5f);
    return cell ? cell : 1u;
}

unsigned int FM_Wordmark_width(unsigned int cell) { return cell * FM_WORDMARK_COLUMNS; }
unsigned int FM_Wordmark_height(unsigned int cell) { return cell * FM_WORDMARK_ROWS; }
unsigned int FM_Wordmark_baseline(unsigned int cell) { return cell * FM_WORDMARK_BASELINE; }

struct Wordmark_Ink {
    Clay_Color color;
    unsigned int cell;
};

static void Wordmark_paint(struct Focal_LayerPainter *painter, const void *context)
{
    const struct Wordmark_Ink *ink = context;
    const float cell = (float)ink->cell;
    for (unsigned int i = 0; i < FM_WORDMARK_RUN_COUNT; ++i) {
        const uint8_t *run = FM_wordmarkRuns[i];
        Focal_LayerPainter_fill(painter, (Clay_BoundingBox){
            cell * run[1], cell * run[0], cell * run[2], cell}, ink->color, ink->color, 0);
    }
}

void FM_Wordmark(Clay_ElementId id, unsigned int cell, Clay_Color color)
{
    const struct Wordmark_Ink ink = {color, cell};
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED((float)FM_Wordmark_width(cell)),
                              CLAY_SIZING_FIXED((float)FM_Wordmark_height(cell))}},
        .custom = {.customData = Focal_LayerLayout_paint(Wordmark_paint, &ink, sizeof ink)},
    }) {}
}

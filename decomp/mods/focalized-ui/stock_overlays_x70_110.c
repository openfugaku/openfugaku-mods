/* Mods' retained screen overlays (lib/screen-cache) over the stock layer:
 * stock blends them into its own OSD frame, which Focal replaces while the
 * layer shows. */
#include "StockDisplay.h"

#include "focal_components.h"
#include "focal_ui.h"
#include "x70_screen_cache.h"

#define OVERLAYS 4u

void Focalized_StockOverlays(void)
{
    struct x70_screen_cache_bitmap bitmaps[OVERLAYS];
    unsigned int count, i;

    count = x70_screen_cache_published(bitmaps, OVERLAYS);
    if (!count) return;
    /* Their own layer, declared after the stock layer, so it draws over the
     * stock layer's full-screen backgrounds (INFO's). */
    FOCAL_LAYER(FOCAL_ID("stock-overlays"),
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT})
    for (i = 0; i < count; ++i) {
        const struct Focal_LayerGLImage image = {
            .pixels = bitmaps[i].pixels, .width = bitmaps[i].width, .height = bitmaps[i].height,
            .pitch = bitmaps[i].width, .revision = bitmaps[i].revision,
        };
        CLAY(FOCAL_IDI("stock-overlay", i), {
            .layout = {.sizing = {CLAY_SIZING_FIXED((float)bitmaps[i].width),
                                  CLAY_SIZING_FIXED((float)bitmaps[i].height)}},
            .floating = {.offset = {(float)bitmaps[i].x, (float)bitmaps[i].y},
                         .attachTo = CLAY_ATTACH_TO_PARENT},
        }) {
            Focal_Image(FOCAL_IDI("stock-overlay-image", i), &image);
        }
    }
}

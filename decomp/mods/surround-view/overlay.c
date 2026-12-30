#include "fm_capture_formats.h"
#include "fm_capture_geometry.h"
#include "fm_features.h"
#include "fm_screen_rows.h"
#include "mask.h"

#if FM_SCREEN_PAINTS_ROWS
/* Without a picture selection, AUTO keeps the full frame. */
static const unsigned int factors[] = {FM_CAPTURE_ZOOMS(FM_CAPTURE_ZOOM_FACTOR) [FM_SURROUND_AUTO_ZOOM] = 0};
volatile int FM_Surround_aspect = FM_PREVIEW_ASPECT;
volatile int FM_Surround_style = FM_PREVIEW_SURROUND;
volatile int FM_Surround_zoom = (FM_PREVIEW_ZOOM == 125) + 2 * (FM_PREVIEW_ZOOM == 140)
                            + 3 * (FM_PREVIEW_ZOOM == 160) + 4 * (FM_PREVIEW_ZOOM == 200)
                            + FM_SURROUND_AUTO_ZOOM * (FM_PREVIEW_ZOOM == 0);

static void draw_surround(const struct FM_ScreenShootingOverlay *frame)
{
    struct FM_SurroundMask mask;
    unsigned int zoom = __atomic_load_n(&FM_Surround_zoom, __ATOMIC_RELAXED);
    int aspect = __atomic_load_n(&FM_Surround_aspect, __ATOMIC_RELAXED);
    int style = __atomic_load_n(&FM_Surround_style, __ATOMIC_RELAXED);
    if (FM_FEATURE_HIDDEN() || zoom >= sizeof factors / sizeof factors[0])
        return;
    struct FM_CaptureFormatsGeometry saved = {.zoom = 100};
    if (aspect == FM_SURROUND_AUTO_ASPECT || zoom == FM_SURROUND_AUTO_ZOOM)
        saved = FM_CaptureFormats_geometry();
    if (FM_Surround_plan(&mask, frame->width, frame->height, aspect, factors[zoom], style, &saved))
        frame->paint(frame->surface, FM_Surround_row, &mask, 1);
}
FM_ON(FM_ScreenShootingOverlay, draw_surround);
#endif

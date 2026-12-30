#include "fm_features.h"
#include "fm_screen_rows.h"
#include "framing_guides.h"

#if FM_SCREEN_PAINTS_ROWS
_Static_assert(FRAMING_GUIDES_ROW_SPANS <= FM_SCREEN_OVERLAY_SPANS, "overlay span capacity");

/* The plane owner serializes frame callbacks. Keep the plan off the GUI stack. */
static struct framing_guides_plan plan;
/* Menu index zero hides the guide. The existing profile IDs start at four. */
volatile int FM_FramingGuide_choice = FM_OVERLAY_GUIDE - FRAMING_GUIDES_GOLDEN_RATIO + 1;

static unsigned int guide_row(void *self, unsigned int y, struct osd_rle_span *spans)
{
    return framing_guides_row(self, (int)y, 0xffffffd0u, spans);
}

static void draw(const struct FM_ScreenShootingOverlay *frame)
{
    int guide = __atomic_load_n(&FM_FramingGuide_choice, __ATOMIC_RELAXED);
    if (FM_FEATURE_HIDDEN() || !guide)
        return;
    int left, top, width, height;
    int thickness = (int)frame->width / 480;
    framing_guides_area(frame->width, frame->height, &left, &top, &width, &height);
    if (framing_guides_plan(&plan, FRAMING_GUIDES_GOLDEN_RATIO + guide - 1, left, top, width, height,
                            thickness < 2 ? 2 : thickness))
        frame->paint(frame->surface, guide_row, &plan, 1);
}
FM_ON(FM_ScreenShootingOverlay, draw);
#endif

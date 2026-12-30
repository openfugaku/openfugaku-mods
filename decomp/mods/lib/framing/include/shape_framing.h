#ifndef FM_SHAPE_FRAMING_H
#define FM_SHAPE_FRAMING_H

/* What the shape features answer when the shooting display asks how to frame the picture. */
#include "shape_aspect.h"
#include "fm_stock_display_framing.h"

_Static_assert((int)SHAPE_BLACK == FM_STOCK_DISPLAY_OUTSIDE_BLACK && (int)SHAPE_SEMI_TRANSPARENT == FM_STOCK_DISPLAY_OUTSIDE_DIM &&
               (int)SHAPE_LINE == FM_STOCK_DISPLAY_OUTSIDE_LINE, "Surround values are the display's");
_Static_assert((int)SHAPE_GUIDE_FIRST == FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO &&
               (int)SHAPE_GUIDE_LAST == FM_STOCK_DISPLAY_GUIDE_DYNAMIC_SYMMETRY, "Guide numbers are the display's");

/* Each feature that draws answers with the same values: whichever comes first is enough. */
static inline void shape_answer_framing(const struct FM_StockDisplayFramingQuery *query)
{
    struct FM_StockDisplayFraming *framing = query->framing;
    const unsigned int owned = FM_Shape_ownedSettings();
    image_aspect_ratio_t aspect = shape_aspect_ratio_current();
    unsigned int width, height;
    int guide, surround = shape_surround_view;
    if (query->picker) framing->previewing = shape_framing_preview(&aspect, &surround) != 0;
    framing->framed = (owned & (1u << SHAPE_ASPECT | 1u << SHAPE_SURROUND)) != 0;
    framing->guided = (owned & 1u << SHAPE_GUIDELINE) != 0;
    framing->aspect_width = aspect.width;
    framing->aspect_height = aspect.height;
    /* The L photo's own size, so native aspects follow stock's table. */
    if (image_size_dimensions(0, aspect, &width, &height)) {
        framing->photo_width = (uint16_t)width;
        framing->photo_height = (uint16_t)height;
    }
    framing->stretch = (uint16_t)shape_desqueeze_ratio();
    framing->outside = (uint8_t)surround;
    if (framing->guided && shape_guide >= SHAPE_GUIDE_FIRST) framing->guide = (int8_t)shape_guide;
    /* A picker edits the guide itself: the display's own guide switch must not hide the preview. */
    if (shape_guideline_preview(&guide)) {
        framing->guide = (int8_t)guide;
        framing->guide_held = guide != FM_STOCK_DISPLAY_GUIDE_STOCK;
    }
}

#endif

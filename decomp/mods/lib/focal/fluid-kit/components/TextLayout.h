#ifndef FOCAL_FLUID_TEXT_LAYOUT_H
#define FOCAL_FLUID_TEXT_LAYOUT_H

#include "Text.h"

struct Focal_FluidTextMotion;

/* The prepared label for this layout pass. Parent components such as the
 * Indicator use its current fitted width before laying out their own parts. */
struct Focal_FluidTextLayout {
    const struct Focal_FluidTextMotion *motion;
    Clay_String text;
    float width;
    unsigned short size;
};

struct Focal_FluidTextLayout Focal_FluidText_prepare(Clay_ElementId id,
    struct Focal_FluidTextProps props);
void Focal_FluidText_draw(Clay_ElementId id, const struct Focal_FluidTextLayout *label,
    Clay_Color color);

#endif

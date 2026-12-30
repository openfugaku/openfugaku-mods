/* Corner fitting and measured boxes for Fluid Kit's components. Ported from
 * box.ts (MIT, Copyright (c) 2026 Mikhail Mogilnikov); the contract is in
 * include/Box.h. The DOM-style reading half is replaced by Focal's layer
 * tree: a component knows its radii from its props and asks the toolkit for
 * the placed frame. */
#include "Box.h"


struct Focal_FluidRadii Focal_FluidRadii_fit(struct Focal_FluidRadii radii,
                                             float width, float height)
{
    const float width_room = width > 0.0f ? width : 0.0f;
    const float height_room = height > 0.0f ? height : 0.0f;
    float factor = 1.0f;
    const float across_top = radii.top_left + radii.top_right;
    const float across_bottom = radii.bottom_left + radii.bottom_right;
    const float down_left = radii.top_left + radii.bottom_left;
    const float down_right = radii.top_right + radii.bottom_right;

    if (width_room < factor * across_top)
        factor = width_room / across_top;
    if (width_room < factor * across_bottom)
        factor = width_room / across_bottom;
    if (height_room < factor * down_left)
        factor = height_room / down_left;
    if (height_room < factor * down_right)
        factor = height_room / down_right;
    if (factor < 1.0f) {
        radii.top_left *= factor;
        radii.top_right *= factor;
        radii.bottom_right *= factor;
        radii.bottom_left *= factor;
    }
    return radii;
}

float Focal_FluidCornerShape_exponent(enum Focal_FluidCornerShape shape)
{
    switch (shape) {
    case FOCAL_FLUID_CORNER_SQUIRCLE: return 2.0f;
    case FOCAL_FLUID_CORNER_BEVEL: return 0.0f;
    case FOCAL_FLUID_CORNER_SCOOP: return -1.0f;
    case FOCAL_FLUID_CORNER_SQUARE: return 8.0f;
    case FOCAL_FLUID_CORNER_NOTCH: return -8.0f;
    default: return 1.0f;
    }
}

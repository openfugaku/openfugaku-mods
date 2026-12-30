#ifndef FOCAL_FLUID_BOX_H
#define FOCAL_FLUID_BOX_H

/* Box geometry from Fluid Kit's `box.ts` (MIT, Copyright (c) 2026 Mikhail
 * Mogilnikov). Coordinates, dimensions, and radii are in layout pixels. */

/* Corner radii, clockwise from the top left. */
struct Focal_FluidRadii {
    float top_left, top_right, bottom_right, bottom_left;
};

/* A measured box and its corner shape as a superellipse exponent. */
struct Focal_FluidMeasuredBox {
    float x, y, width, height;
    struct Focal_FluidRadii radii;
    float shape;
};

/* Supported corner-shape values. */
enum Focal_FluidCornerShape {
    FOCAL_FLUID_CORNER_ROUND = 1,
    FOCAL_FLUID_CORNER_SQUIRCLE = 2,
    FOCAL_FLUID_CORNER_BEVEL = 0,
    FOCAL_FLUID_CORNER_SCOOP = -1,
    FOCAL_FLUID_CORNER_SQUARE = 8,
    FOCAL_FLUID_CORNER_NOTCH = -8,
};

/* Fit four radii to the box. If adjacent radii exceed a side, scale all four
 * by the same factor. Width, height, and radii are in layout pixels. */
struct Focal_FluidRadii Focal_FluidRadii_fit(struct Focal_FluidRadii radii,
                                             float width, float height);

/* Return the superellipse exponent for a supported shape. */
float Focal_FluidCornerShape_exponent(enum Focal_FluidCornerShape shape);

#endif

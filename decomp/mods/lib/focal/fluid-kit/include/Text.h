#ifndef FOCAL_FLUID_TEXT_H
#define FOCAL_FLUID_TEXT_H

#include "clay.h"

/* A single-line label that keeps shared glyphs in motion when text changes.
 * Its fitted width animates with the glyphs, so enclosing controls can fit it.
 * Labels over 32 Unicode code points or containing line breaks draw as plain
 * text. */
struct Focal_FluidTextProps {
    const char *text;
    Clay_Color color;
    unsigned short size; /* defaults to 16 */
    unsigned char roll_digits; /* changed digits roll with the displayed number */
    unsigned char instant;     /* change immediately, including for reduced motion */
};

void Focal_FluidText(Clay_ElementId id, struct Focal_FluidTextProps props);
#define FOCAL_FLUID_TEXT(id, ...) \
    Focal_FluidText(id, (struct Focal_FluidTextProps){__VA_ARGS__})

#endif

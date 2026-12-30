#ifndef FOCAL_FLUID_KIT_INTERNAL_H
#define FOCAL_FLUID_KIT_INTERNAL_H

/* What Fluid Kit's components share inside lib/focal/fluid-kit: the public
 * API, the toolkit, and the small color and text helpers its Clay
 * declarations use. Core modules must not include this header; they stay on
 * the public core headers. Of the toolkit they use only its animation table
 * (core/Motion.c), so the checks of their springs run in a toolkit with one
 * owned layer and no component. */

#include "FluidKit.h"
#include "focal_layout_text.h"
#include "focal_ui.h"

static inline Clay_CornerRadius Focal__Fluid_cornerRadius(struct Focal_FluidRadii radii)
{
    return (Clay_CornerRadius){
        .topLeft = radii.top_left, .topRight = radii.top_right,
        .bottomLeft = radii.bottom_left, .bottomRight = radii.bottom_right,
    };
}

/* UTF-8 text as a Clay string pointing at the caller's bytes. */
static inline Clay_String Focal_Fluid_text(const char *utf8)
{
    unsigned int length = 0;
    if (!utf8) return (Clay_String){0};
    while (utf8[length]) ++length;
    return length ? Focal_text(utf8, length) : (Clay_String){0};
}

/* Linear mix of two colors, `amount` 0 for `a` and 1 for `b`. */
static inline Clay_Color Focal_Fluid_mix(Clay_Color a, Clay_Color b, float amount)
{
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;
    return (Clay_Color){
        (float)(a.r + (b.r - a.r) * amount),
        (float)(a.g + (b.g - a.g) * amount),
        (float)(a.b + (b.b - a.b) * amount),
        (float)(a.a + (b.a - a.a) * amount),
    };
}

/* The same color at a fraction of its alpha. */
static inline Clay_Color Focal_Fluid_withAlpha(Clay_Color color, float alpha)
{
    color.a *= alpha;
    return color;
}

#endif

#ifndef FOCAL_FLUID_LAYOUT_H
#define FOCAL_FLUID_LAYOUT_H

#include <stdint.h>
#include "Motion.h"

/* Layout, from Fluid Kit's layout/index.ts (MIT, Copyright (c) 2026 Mikhail
 * Mogilnikov). Declare items in their new order. A stable key carries its
 * presentation and velocity across inserts, reorders, resizes, and removals. */
#define FOCAL_FLUID_LAYOUT_ITEMS 12u

struct Focal_FluidLayoutItem {
    uint32_t key;          /* unique and nonzero */
    unsigned short height; /* 0: row_height, or fit the child when both are 0 */
    unsigned short width;  /* horizontal mode only, 0 uses the container width */
};

/* Declare the item's contents. An explicit height follows the animated box.
 * For a fit-height item, height is 0, and the callback declares content that
 * sizes itself. Layout measures it and clips it to the animated box. Keep
 * removed content available during its exit and omit interactive controls
 * when departing. */
typedef void (*Focal_FluidLayoutDraw)(void *context, uint32_t key,
    float width, float height, int departing);

struct Focal_FluidLayoutProps {
    const struct Focal_FluidLayoutItem *items;
    unsigned int count;
    unsigned short width, row_height, gap;
    unsigned char columns;   /* 0 or 1: list; more: equal-width grid */
    unsigned char horizontal; /* arrange items side by side using their widths */
    unsigned char immediate; /* apply layout changes in the current pass */
    unsigned char instant_size; /* resize immediately while positions still spring */
    struct Focal_FluidSpring spring; /* zero duration: snappy */
    const struct Focal_FluidTransition *enter, *exit; /* 0: fade and scale */
    Focal_FluidLayoutDraw draw;
    void (*on_start)(void *context);
    void (*on_rest)(void *context);
    void *context;
};

void Focal_FluidLayout(struct Focal_FluidLayoutProps props);
#define FOCAL_FLUID_LAYOUT(...) Focal_FluidLayout((struct Focal_FluidLayoutProps){__VA_ARGS__})
#endif

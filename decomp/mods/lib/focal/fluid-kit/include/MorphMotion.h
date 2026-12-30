#ifndef FOCAL_FLUID_MORPH_MOTION_H
#define FOCAL_FLUID_MORPH_MOTION_H

#include "Motion.h"
#include "Box.h"

enum Focal_FluidMorphChannel {
    FOCAL_FLUID_MORPH_X, FOCAL_FLUID_MORPH_Y,
    FOCAL_FLUID_MORPH_WIDTH, FOCAL_FLUID_MORPH_HEIGHT,
    FOCAL_FLUID_MORPH_PROGRESS, FOCAL_FLUID_MORPH_CHANNELS,
};

struct Focal_FluidMorphBox { float x, y, width, height; };

struct Focal_FluidMorphParts {
    struct Focal_FluidMorphBox box[2];
    float opacity[2];
};

struct Focal_FluidMorphContents {
    float opacity[2], scale[2], blur[2];
    float fill_progress, corner_progress;
    unsigned int small;
};

struct Focal_FluidSpringSet Focal_FluidMorphSprings(
    int grow, const struct Focal_FluidSpringSet *override);
double Focal_FluidMorphShrinkHoldMs(const struct Focal_FluidSpringSet *springs);
/* Size of a lifted shape's remaining pane, where presence is 1 at
 * the grouped endpoint and 0 at the other endpoint. */
float Focal_FluidMorphStubScale(float presence);
/* Clamp both endpoint exponents before interpolating eased progress. */
float Focal_FluidMorphCornerShape(float from, float to, float corner_progress);
struct Focal_FluidMorphContents Focal_FluidMorphContents(
    struct Focal_FluidMorphBox from, struct Focal_FluidMorphBox to, float progress);
/* Interpolate the fitted endpoints using the eased corner progress, then
 * fit the result to the current spring-driven size. */
struct Focal_FluidRadii Focal_FluidMorphRadii(
    struct Focal_FluidRadii from, struct Focal_FluidRadii to,
    float width, float height, float corner_progress);
void Focal_FluidMorphTarget(struct Focal_FluidMorphBox box, float progress,
                           float values[FOCAL_FLUID_MORPH_CHANNELS]);
struct Focal_FluidMorphParts Focal_FluidMorphParts(
    struct Focal_FluidMorphBox from, struct Focal_FluidMorphBox to,
    struct Focal_FluidMorphBox from_part, struct Focal_FluidMorphBox to_part,
    struct Focal_FluidMorphBox shape, float progress);

#endif

#ifndef FOCAL_FLUID_LAYOUT_MOTION_H
#define FOCAL_FLUID_LAYOUT_MOTION_H

#include "Layout.h"

enum Focal_FluidLayoutChannel {
    LAYOUT_X, LAYOUT_Y, LAYOUT_WIDTH, LAYOUT_HEIGHT, LAYOUT_PRESENCE, LAYOUT_CHANNELS,
};

struct Focal_FluidLayoutTarget {
    uint32_t key;
    float x, y, width, height;
};

struct Focal_FluidLayoutTrack {
    struct Focal_FluidMotion motion;
    struct Focal_FluidTransition transition;
    uint32_t key;
    unsigned char present;
};

struct Focal_FluidLayoutAppearance {
    float x, y, opacity, scale, blur;
};

struct Focal_FluidLayoutMotion {
    struct Focal_FluidLayoutTrack tracks[FOCAL_FLUID_LAYOUT_ITEMS * 2];
    struct Focal_FluidMotion height;
    unsigned char initialized, moving;
};

struct Focal_FluidLayoutMotionOptions {
    struct Focal_FluidSpring spring;
    const struct Focal_FluidTransition *enter, *exit;
    unsigned char immediate, instant_size;
};

/* The owned layer whose animations the springs are: the height's channel
 * and LAYOUT_CHANNELS for each track. Attach before the first `set`. */
void Focal_FluidLayoutMotion_attach(struct Focal_FluidLayoutMotion *layout, uint32_t layer_id);
void Focal_FluidLayoutMotion_set(struct Focal_FluidLayoutMotion *layout,
    const struct Focal_FluidLayoutTarget *targets, unsigned int count,
    const struct Focal_FluidLayoutMotionOptions *options, double now_ms);
/* Read every spring as the frame presented at `now_ms` will show it. Return
 * nonzero while any moves; a departed item's track is free once it rests. */
int Focal_FluidLayoutMotion_follow(struct Focal_FluidLayoutMotion *layout, double now_ms);
struct Focal_FluidLayoutAppearance Focal_FluidLayoutTrack_appearance(
    const struct Focal_FluidLayoutTrack *track);

#endif

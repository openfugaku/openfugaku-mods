#ifndef FOCAL_FLUID_TEXT_MOTION_H
#define FOCAL_FLUID_TEXT_MOTION_H

#include "Motion.h"

enum { FOCAL_FLUID_TEXT_GLYPHS = 32, FOCAL_FLUID_TEXT_TRACKS = 2 * FOCAL_FLUID_TEXT_GLYPHS };

struct Focal_FluidTextGlyph {
    float x;
    unsigned char length, place;
    char bytes[4];
};

struct Focal_FluidTextRun {
    struct Focal_FluidTextGlyph glyphs[FOCAL_FLUID_TEXT_GLYPHS];
    float width, number;
    unsigned int count;
};

struct Focal_FluidTextPose { float x, y, alpha; };

struct Focal_FluidTextTrack {
    struct Focal_FluidTextGlyph glyph;
    struct Focal_FluidTextPose from;
    float end_y;
};

struct Focal_FluidTextMotion {
    struct Focal_FluidTextTrack tracks[FOCAL_FLUID_TEXT_TRACKS];
    struct Focal_FluidMotion progress; /* 0 at the previous text, 1 at the target */
    float from_width, width, number;
    unsigned int count, target_count;
    unsigned char initialized, moving;
};

/* Decode a single line and optionally number its digits by place, from the right.
 * The caller supplies measured advances before setting the new target. */
int Focal_FluidTextRun_read(struct Focal_FluidTextRun *run, const char *text, int roll_digits);
/* The owned layer whose first animation channel the progress spring is.
 * Attach before the first `set`. */
void Focal_FluidTextMotion_attach(struct Focal_FluidTextMotion *motion, uint32_t layer_id);
void Focal_FluidTextMotion_set(struct Focal_FluidTextMotion *motion,
    const struct Focal_FluidTextRun *run, float height, int instant, double now_ms);
/* Read the progress as the frame presented at `now_ms` will show it. Return
 * nonzero while the glyphs move. */
int Focal_FluidTextMotion_follow(struct Focal_FluidTextMotion *motion, double now_ms);
/* The progress last read, 0 to 1. */
float Focal_FluidTextMotion_progress(const struct Focal_FluidTextMotion *motion);
float Focal_FluidTextMotion_width(const struct Focal_FluidTextMotion *motion);
struct Focal_FluidTextPose Focal_FluidTextMotion_pose(const struct Focal_FluidTextMotion *motion,
    unsigned int track);

#endif

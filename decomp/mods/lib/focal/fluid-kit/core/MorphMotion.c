#include "MorphMotion.h"
#include "FluidMath.h"

/* Fluid Kit's morph/index.ts (MIT, Copyright (c) 2026 Mikhail Mogilnikov). */

static float clamp(float v) { return fluid_min(1, fluid_max(0, v)); }
static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float smooth(float t) { return t * t * (3 - 2 * t); }

struct Focal_FluidSpringSet Focal_FluidMorphSprings(
    int grow, const struct Focal_FluidSpringSet *override)
{
    static const struct Focal_FluidSpring defaults[2][FOCAL_FLUID_MORPH_CHANNELS] = {
        {{0.26f, 0.1f, 0.1f}, {0.30f, 0.1f, 0.1f}, {0.24f, 0.1f, 0.1f},
         {0.28f, 0.1f, 0.1f}, {0.22f, 0.1f, 0.1f}},
        {{0.19f, 0.35f, 0.15f}, {0.25f, 0.53f, 0.15f}, {0.34f, 0.12f, 0.12f},
         {0.34f, 0.12f, 0.12f}, {0.30f, 0.1f, 0.1f}},
    };
    struct Focal_FluidSpringSet out = {.per_channel = 1};
    for (unsigned int i = 0; i < FOCAL_FLUID_MORPH_CHANNELS; ++i) {
        const struct Focal_FluidSpring spring = override ?
            (override->per_channel ? override->channel[i] : override->shared) :
            (struct Focal_FluidSpring){0};
        out.channel[i] = spring.duration > 0 ? spring : defaults[!!grow][i];
    }
    return out;
}

double Focal_FluidMorphShrinkHoldMs(const struct Focal_FluidSpringSet *springs)
{
    const struct Focal_FluidSpring width = springs->per_channel ?
        springs->channel[FOCAL_FLUID_MORPH_WIDTH] : springs->shared;
    return 120.0 * width.duration;
}

float Focal_FluidMorphStubScale(float presence)
{
    /* STUB_SPAN in the upstream flight: only scale near the grouped state. */
    return smooth(clamp((presence - 0.65f) / 0.35f));
}

static float corner_shape(float exponent)
{
    if (!__builtin_isfinite(exponent)) return 1;
    return fluid_min(8, fluid_max(-8, exponent));
}

float Focal_FluidMorphCornerShape(float from, float to, float corner_progress)
{
    const float shape = mix(corner_shape(from), corner_shape(to), corner_progress);
    return fluid_floor(shape * 1000 + 0.5f) / 1000;
}

struct Focal_FluidMorphContents Focal_FluidMorphContents(
    struct Focal_FluidMorphBox from, struct Focal_FluidMorphBox to, float progress)
{
    const unsigned int small = from.width * from.height <= to.width * to.height ? 0 : 1;
    const unsigned int big = 1 - small;
    const float from_small = small ? 1 - progress : progress;
    const float revealed = (from_small - 0.08f) / 0.87f;
    const float big_unrevealed = 1 - smooth(clamp(revealed));
    const float fill = smooth(clamp(from_small / 0.6f));
    struct Focal_FluidMorphContents contents = {.small = small};
    contents.opacity[small] = 1 - smooth(clamp(from_small / 0.3f));
    contents.scale[small] = 1;
    contents.opacity[big] = smooth(clamp(revealed / 0.65f));
    contents.scale[big] = 1 + 0.45f * big_unrevealed;
    contents.blur[big] = 14 * big_unrevealed;
    contents.fill_progress = small ? 1 - fill : fill;
    contents.corner_progress = smooth(clamp(progress));
    return contents;
}

struct Focal_FluidRadii Focal_FluidMorphRadii(
    struct Focal_FluidRadii from, struct Focal_FluidRadii to,
    float width, float height, float corner_progress)
{
    const struct Focal_FluidRadii radii = {
        .top_left = mix(from.top_left, to.top_left, corner_progress),
        .top_right = mix(from.top_right, to.top_right, corner_progress),
        .bottom_right = mix(from.bottom_right, to.bottom_right, corner_progress),
        .bottom_left = mix(from.bottom_left, to.bottom_left, corner_progress),
    };
    return Focal_FluidRadii_fit(radii, width, height);
}

void Focal_FluidMorphTarget(struct Focal_FluidMorphBox box, float progress,
                           float values[FOCAL_FLUID_MORPH_CHANNELS])
{
    values[FOCAL_FLUID_MORPH_X] = box.x + box.width * 0.5f;
    values[FOCAL_FLUID_MORPH_Y] = box.y + box.height * 0.5f;
    values[FOCAL_FLUID_MORPH_WIDTH] = box.width;
    values[FOCAL_FLUID_MORPH_HEIGHT] = box.height;
    values[FOCAL_FLUID_MORPH_PROGRESS] = progress;
}

/* Hold a piece to its nearest edge or the middle of its state. Locate that
 * hold point again in the shape's current extent. */
static float held_center(float start, float length, float original, float current)
{
    const float before = start;
    const float after = original - start - length;
    const float offset = start + (length - original) * 0.5f;
    if (fluid_abs(offset) <= fluid_min(before, after)) return current * 0.5f + offset;
    if (before <= after) return before + length * 0.5f;
    return current - after - length * 0.5f;
}

static int has_part(struct Focal_FluidMorphBox part)
{
    return part.width > 0 && part.height > 0;
}

struct Focal_FluidMorphParts Focal_FluidMorphParts(
    struct Focal_FluidMorphBox from, struct Focal_FluidMorphBox to,
    struct Focal_FluidMorphBox from_part, struct Focal_FluidMorphBox to_part,
    struct Focal_FluidMorphBox shape, float progress)
{
    struct Focal_FluidMorphParts parts = {0};
    if (!has_part(from_part) || !has_part(to_part)) {
        if (has_part(from_part)) {
            parts.box[0] = from_part;
            parts.opacity[0] = 1 - smooth(clamp(progress / 0.3f));
        }
        if (has_part(to_part)) {
            parts.box[1] = to_part;
            parts.opacity[1] = smooth(clamp((progress - 0.5f) / 0.5f));
        }
        return parts;
    }

    const int grow = from.width * from.height <= to.width * to.height;
    const struct Focal_FluidMorphBox small = grow ? from : to;
    const struct Focal_FluidMorphBox big = grow ? to : from;
    const struct Focal_FluidMorphBox in_small = grow ? from_part : to_part;
    const struct Focal_FluidMorphBox in_big = grow ? to_part : from_part;
    const float dw = big.width - small.width, dh = big.height - small.height;
    float size = 0;
    int sides = 0;
    if (fluid_abs(dw) >= 1) { size += (shape.width - small.width) / dw; ++sides; }
    if (fluid_abs(dh) >= 1) { size += (shape.height - small.height) / dh; ++sides; }
    size = clamp(sides ? size / sides : grow ? progress : 1 - progress);

    const float width = mix(in_small.width, in_big.width, size);
    const float height = mix(in_small.height, in_big.height, size);
    const float cx = mix(small.x + in_small.x + in_small.width * 0.5f - shape.x,
        held_center(in_big.x, in_big.width, big.width, shape.width), size);
    const float cy = mix(small.y + in_small.y + in_small.height * 0.5f - shape.y,
        held_center(in_big.y, in_big.height, big.height, shape.height), size);
    const struct Focal_FluidMorphBox endpoints[2] = {from_part, to_part};
    for (unsigned int i = 0; i < 2; ++i) {
        const struct Focal_FluidMorphBox end = endpoints[i];
        const float scale = fluid_sqrt((width / end.width) * (height / end.height));
        const float w = end.width * scale, h = end.height * scale;
        parts.box[i] = (struct Focal_FluidMorphBox){cx - w * 0.5f, cy - h * 0.5f, w, h};
    }

    const float cross = clamp((progress - 0.2f) / 0.6f);
    parts.opacity[0] = 1 - smooth(clamp(cross * 2 - 1));
    parts.opacity[1] = smooth(clamp(cross * 2));
    return parts;
}

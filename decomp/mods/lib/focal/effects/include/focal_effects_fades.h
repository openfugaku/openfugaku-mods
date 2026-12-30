#ifndef FOCAL_EFFECTS_FADES_H
#define FOCAL_EFFECTS_FADES_H

#include "focal_effects.h"

extern uint8_t Focal_Effects_edgeFilter;

struct Focal_EffectsFadeProfile {
    unsigned int count;
    struct Focal_EffectsFadeRamp fades[];
};

const struct Focal_EffectsFadeProfile *Focal_Effects_fadeProfile(
    const struct Focal_LayerGLCustomFrame *frame);

/* Sample the quadratic fade at quarter intervals and interpolate the samples. */
static inline float Focal_Effects_fadeAmount(float distance, float length)
{
    if (length <= 0 || distance >= length) return 0;
    if (distance <= 0) return 1;
    const float part = distance * 4 / length;
    const int segment = (int)part;
    const float from = 1 - segment * 0.25f, to = from - 0.25f;
    return from * from + (part - segment) * (to * to - from * from);
}

static inline int Focal_Effects_fadeIntersects(const struct Focal_EffectsFadeProfile *profile,
                                                float left, float top, float right, float bottom)
{
    for (unsigned int i = 0; profile && i < profile->count; ++i) {
        const struct Focal_EffectsFadeRamp *fade = &profile->fades[i];
        const float first = fade->axis ? top : left, last = fade->axis ? bottom : right;
        if ((fade->start > 0 && first < fade->first + fade->start) ||
            (fade->end > 0 && last > fade->last - fade->end)) return 1;
    }
    return 0;
}

static inline float Focal_Effects_fadeOpacity(const struct Focal_EffectsFadeProfile *profile,
                                              float x, float y)
{
    float opacity = 1;
    for (unsigned int i = 0; profile && i < profile->count; ++i) {
        const struct Focal_EffectsFadeRamp *fade = &profile->fades[i];
        const float point = fade->axis ? y : x;
        opacity *= 1 - fade->strength * Focal_Effects_fadeAmount(point - fade->first, fade->start);
        opacity *= 1 - fade->strength * Focal_Effects_fadeAmount(fade->last - point, fade->end);
    }
    return opacity;
}

#endif

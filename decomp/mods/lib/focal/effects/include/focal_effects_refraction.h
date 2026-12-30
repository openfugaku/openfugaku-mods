#ifndef FOCAL_EFFECTS_REFRACTION_H
#define FOCAL_EFFECTS_REFRACTION_H

#include "focal_effects_payloads.h"
#include "focal_display_list.h"

/* Both compositors sample the same frame-wide lens grid. Offsets are in
 * logical screen pixels, positive toward the right and bottom. */
static inline unsigned int Focal_LayerGL_refractionDivisions(unsigned int quality_loss)
{
    if (quality_loss & FOCAL_EFFECTS_THUMB_REFRACTION) return 3;
    return quality_loss < 50 ? 4u : 3u;
}

/* The held slider's 6 pt rail stays 6 pt across a 38 pt thumb.
 * Leave the middle quarter undistorted. Outside it, sample farther
 * from center: the 28 pt switch track spans 21.3 pt in a 39 pt thumb. */
static inline float Focal_LayerGL_gridPoint(float start, float end, unsigned int i,
                                            unsigned int divisions, unsigned int quality)
{
    if (quality & FOCAL_EFFECTS_THUMB_REFRACTION) {
        const float stops[] = {0, 0.375f, 0.625f, 1};
        return start + (end - start) * stops[i];
    }
    return start + (end - start) * i / divisions;
}

static inline float Focal_LayerGL_thumbOffset(float start, float end, float position, unsigned int strength)
{
    float d = position - (start + end) * 0.5f;
    float outer = (d < 0 ? -d : d) - (end - start) * 0.125f;
    if (outer <= 0) return 0;
    float displacement = outer * 0.57f;
    if (displacement > 24) displacement = 24;
    return (d < 0 ? -displacement : displacement) * (strength / 24.0f);
}

static inline void Focal_LayerGL_refractionAxis(float start, float end, float position,
                                                unsigned int divisions, float *envelope, float *bend)
{
    if (position <= start || position >= end) {
        *envelope = *bend = 0;
        return;
    }
    const float grid = (position - start) * divisions / (end - start);
    const unsigned int cell = (unsigned int)grid < divisions ? (unsigned int)grid : divisions - 1;
    const float t = grid - cell;
    const float left = 2.0f * cell / divisions - 1;
    const float right = 2.0f * (cell + 1) / divisions - 1;
    const float l = (1 - left * left) * (1 - t);
    const float r = (1 - right * right) * t;
    *envelope = l + r;
    *bend = left * l + right * r;
}

static inline void Focal_LayerGL_refractionOffset(const short box[4], const struct Focal_BackdropCorners *corners, unsigned int strength,
                                                  unsigned int quality_loss, float x, float y,
                                                  float *dx, float *dy)
{
    if (quality_loss & FOCAL_EFFECTS_THUMB_REFRACTION) {
        *dx = Focal_LayerGL_thumbOffset(box[0], box[2], x, strength);
        *dy = Focal_LayerGL_thumbOffset(box[1], box[3], y, strength);
        return;
    }
    const unsigned int divisions = Focal_LayerGL_refractionDivisions(quality_loss);
    float ex, ey, bx, by;
    Focal_LayerGL_refractionAxis(box[0], box[2], x, divisions, &ex, &bx);
    Focal_LayerGL_refractionAxis(box[1], box[3], y, divisions, &ey, &by);
    const int width = box[2] - box[0], height = box[3] - box[1];
    const int minor = width < height ? width : height;
    /* Inverse texture mapping: sample toward the optical center. Bound the
     * displacement in proportion to thumb size, even at full lens strength. */
    float gain = strength < minor * 0.125f ? strength : minor * 0.125f;
    const int right = x > box[0] + width * 0.5f, bottom = y > box[1] + height * 0.5f;
    int corner = right + 2 * bottom;
    float rx = corners ? corners->x[corner] : 0, ry = corners ? corners->y[corner] : 0;
    const float u = rx - (right ? box[2] - x : x - box[0]);
    const float v = ry - (bottom ? box[3] - y : y - box[1]);
    if (u > 0 && v > 0 && rx && ry) {
        const float a = (u / rx) * (u / rx), b = (v / ry) * (v / ry);
        gain *= a + b >= 1 ? 0 : (1 - a - b) / ((1 - a) * (1 - b));
    }
    *dx = -gain * bx * ey;
    *dy = -gain * by * ex;
}

#endif

#ifndef FOCAL_RIM_COVERAGE_H
#define FOCAL_RIM_COVERAGE_H

#include <stdint.h>

enum { FOCAL_RIM_ANGLES = 16, FOCAL_RIM_PHASES = 48 };
extern const uint8_t Focal_rimMask[FOCAL_RIM_ANGLES + 1][FOCAL_RIM_PHASES + 1];

typedef struct { unsigned int index; float fraction; } Focal_RimAngle;

/* Fold a nonzero tangent normal into one octant. Reuse the result for
 * parallel cuts through the same pixel (fill, inset and outset). */
static inline Focal_RimAngle Focal_rimAngle(float nx, float ny)
{
    const float x = __builtin_fabsf(nx), y = __builtin_fabsf(ny);
    const float at = FOCAL_RIM_ANGLES * (x < y ? x : y) / (x > y ? x : y);
    const unsigned int index = at >= FOCAL_RIM_ANGLES ? FOCAL_RIM_ANGLES - 1 : (unsigned int)at;
    return (Focal_RimAngle){index, at - index};
}

/* Pixel coverage on the interior side of a tangent, distance in pixels
 * (negative inside). The interior half of the mask is the complement. */
static inline float Focal_rimCoverage(float distance, Focal_RimAngle angle)
{
    const float phase = __builtin_fabsf(distance) * 64;
    if (phase >= FOCAL_RIM_PHASES) return distance <= 0;
    const unsigned int j = (unsigned int)phase;
    const float f = phase - j;
    const uint8_t *a = Focal_rimMask[angle.index] + j, *b = Focal_rimMask[angle.index + 1] + j;
    const float low = a[0] + f * (a[1] - a[0]);
    const float high = b[0] + f * (b[1] - b[0]);
    const float outside = (low + angle.fraction * (high - low)) / 254;
    return distance > 0 ? outside : 1 - outside;
}

#endif

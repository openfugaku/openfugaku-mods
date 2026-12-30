#include "Drag.h"

#include "focal_curve.h"
#include "focal_motion_math.h"

/* Fluid Kit drag/index.ts (MIT, Copyright (c) 2026 Mikhail Mogilnikov). */
struct Focal_FluidSpring Focal_FluidDragSpring(void)
{
    return (struct Focal_FluidSpring){0.4f, 0.0f, 0.0f};
}

/* iOS's rubber band: how far a pull of `over` pixels past an edge shows. */
float Focal_FluidDragBand(float over, float size, float coefficient)
{
    if (size <= 0.0f || coefficient <= 0.0f) return 0.0f;
    return (1.0f - 1.0f / ((over * coefficient) / size + 1.0f)) * size;
}

/* The pull a shown rubber band came from, its inverse. */
float Focal_FluidDragUnband(float shown, float size, float coefficient)
{
    if (size <= 0.0f || coefficient <= 0.0f) return shown;
    if (shown <= 0.0f) return shown;
    const float capped = shown > size * 0.99f ? size * 0.99f : shown;
    return (size / coefficient) * (shown / (size - capped));
}

float Focal_FluidDragProject(float velocity, float deceleration)
{
    const float kept = deceleration > 0.9999f ? 0.9999f : deceleration;
    if (!(kept > 0.0f)) return 0.0f;
    /* A velocity that keeps `kept` of itself each millisecond decays at
     * -1000 ln(kept) per second; it coasts to that curve's rest. */
    const struct Focal_Curve coast = Focal_Curve_decay(-1000.0f * Focal_logPositive(kept), 0.0f);
    const struct Focal_CurveState release = {.velocity = velocity};
    return Focal_Curve_restValue(&coast, &release, 0.0f);
}

struct Focal_FluidDragHandoff Focal_FluidDragHandoff(float sheet, float open,
                                                   float initial_scroll)
{
    /* A downward pull pays back the existing scroll offset before it can
     * move the sheet. Upward travel past open becomes content scroll. */
    const float travel = sheet - open - initial_scroll;
    return travel >= 0 ? (struct Focal_FluidDragHandoff){open + travel, 0} :
        (struct Focal_FluidDragHandoff){open, -travel};
}

/* Where a release from `velocity` comes to rest, as a scroll's deceleration
 * does: where its decay coasts to, then the nearest snap. */
unsigned int Focal_FluidDragSnap(const struct Focal_FluidDragPoint *points,
                                 unsigned int count,
                                 struct Focal_FluidDragPoint position,
                                 struct Focal_FluidDragPoint velocity, float deceleration)
{
    const float rest_x = position.x + Focal_FluidDragProject(velocity.x, deceleration);
    const float rest_y = position.y + Focal_FluidDragProject(velocity.y, deceleration);
    float best = 0.0f;
    unsigned int i, chosen = 0;
    if (!count || !points) return 0;
    for (i = 0; i < count; ++i) {
        const float dx = points[i].x - rest_x, dy = points[i].y - rest_y;
        const float distance = dx * dx + dy * dy;
        if (i == 0 || distance < best) {
            best = distance;
            chosen = i;
        }
    }
    return chosen;
}


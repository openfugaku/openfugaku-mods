/* The Liquid Blur volume field from blur/group.ts (MIT, Copyright (c) 2026
 * Mikhail Mogilnikov). The renderer chooses where to sample this field. */
#include "GlassVolume.h"
#include "FluidMath.h"
#include "focal_motion_math.h"
#include "focal_rim_coverage.h"

static float unit(float value)
{
    return fluid_min(1, fluid_max(0, value));
}

/* log(base) on (0, 1], for the small falloff table. Reduce to [0.5, 1]
 * where the odd series in z = (base - 1) / (base + 1) converges quickly. */
static float log_unit(float base)
{
    int shift = 0;
    while (base < 0.5f) {
        base *= 2;
        ++shift;
    }
    const float z = (base - 1) / (base + 1);
    const float zz = z * z;
    const float sum = 1 + zz * (1.0f / 3.0f + zz * (1.0f / 5.0f +
        zz * (1.0f / 7.0f + zz * (1.0f / 9.0f + zz / 11.0f))));
    return 2 * z * sum - shift * 0.6931471805599453f;
}

void Focal_FluidGlassVolume_init(struct Focal_FluidGlassVolume *volume,
                                 const struct Focal_FluidBlob *blob,
                                 const struct Focal_FluidGlassLook *look)
{
    volume->blob = blob;
    volume->look = look;
    volume->reach = fluid_max(look->ends > 0 ? look->reach : 0,
                               look->rows > 0 ? look->rows_reach : 0);
    volume->glow = look->glow * look->depth_scale;
    if (volume->glow > 0)
        volume->reach = fluid_max(volume->reach, look->glow_size);
    volume->melt_reach = 2 * look->reach;
    volume->fillet_diameter = 0;
    if (blob->shape_count == 2) {
        for (unsigned int i = 0; i < blob->neck_count; ++i) {
            const struct Focal_FluidNeck *neck = &blob->necks[i];
            for (unsigned int j = 0; j < neck->point_count; ++j)
                if (neck->arc[j])
                    volume->fillet_diameter = fluid_max(volume->fillet_diameter, 2 * neck->arc_radius[j]);
        }
    }
    if (!volume->reach) return;

    /* (1 - t)^focus, interpolated between entries. */
    for (unsigned int i = 0; i < FOCAL_FLUID_GLASS_VOLUME_STEPS; ++i) {
        const float base = (float)(FOCAL_FLUID_GLASS_VOLUME_STEPS - i)
            / FOCAL_FLUID_GLASS_VOLUME_STEPS;
        volume->falloff[i] = Focal_expNegative(look->focus * log_unit(base));
    }
    volume->falloff[FOCAL_FLUID_GLASS_VOLUME_STEPS] = 0;
}

/* Chebyshev distance to the bounding box is a lower bound on the distance
 * to the pane. Every point on a rolling fillet lies within one diameter of
 * both panes. An overlap is already contained in both bounding boxes. */
static float box_gap(const struct Focal_FluidShape *pane, float x, float y)
{
    const float dx = fluid_max(pane->x - x, x - (pane->x + pane->width));
    const float dy = fluid_max(pane->y - y, y - (pane->y + pane->height));
    return fluid_max(dx, dy);
}

void Focal_FluidGlassVolume_nearest(const struct Focal_FluidGlassVolume *volume,
                                    float x, float y, struct Focal_FluidNearest *edge)
{
    const struct Focal_FluidBlob *blob = volume->blob;
    const struct Focal_FluidShape *pane = blob->shapes;
    float clearance = FLUID_INFINITY;
    if (blob->shape_count == 2) {
        const float a = box_gap(pane, x, y), b = box_gap(pane + 1, x, y);
        if (a > b) ++pane;
        clearance = fluid_max(a, b) - volume->fillet_diameter;
    }
    if ((blob->shape_count == 1 || blob->shape_count == 2) && clearance > 0 && pane->radius > 0) {
        const float hx = pane->width * 0.5f, hy = pane->height * 0.5f;
        const float px = x - (pane->x + hx), py = y - (pane->y + hy);
        const float dx = fluid_abs(px) - (hx - pane->radius);
        const float dy = fluid_abs(py) - (hy - pane->radius);
        float nx = 0, ny = 0, distance;
        if (dx > 0 && dy > 0) {
            const float length = fluid_sqrt(dx * dx + dy * dy);
            distance = length - pane->radius;
            nx = dx / length;
            ny = dy / length;
        } else if (dx > dy) {
            distance = dx - pane->radius;
            nx = 1;
        } else {
            distance = dy - pane->radius;
            ny = 1;
        }
        if (fluid_abs(distance) < clearance) {
            *edge = (struct Focal_FluidNearest){fluid_abs(distance),
                px < 0 ? -nx : nx, py < 0 ? -ny : ny, distance < 0};
            return;
        }
    }
    Focal_FluidBlobNearest(blob->edges, blob->edge_count, x, y, edge);
}

static float falloff(const struct Focal_FluidGlassVolume *volume, float depth, float reach)
{
    if (depth >= reach) return 0;
    const float at = depth * FOCAL_FLUID_GLASS_VOLUME_STEPS / reach;
    const unsigned int index = (unsigned int)at;
    if (index >= FOCAL_FLUID_GLASS_VOLUME_STEPS) return 0;
    const float left = volume->falloff[index];
    return left + (at - index) * (volume->falloff[index + 1] - left);
}

static float glow_at(const struct Focal_FluidGlassVolume *volume, float depth)
{
    const float size = volume->look->glow_size;
    return depth < size ? volume->glow * (1 - depth / size) : 0;
}

static float melt_at(const struct Focal_FluidGlassVolume *volume, float x, float y)
{
    const struct Focal_FluidBlob *blob = volume->blob;
    float amount = 0;
    for (unsigned int i = 0; i < blob->melt_count; ++i) {
        const struct Focal_FluidMelt *melt = &blob->melts[i];
        const float depth = Focal_FluidPolygon(x, y, melt->core, melt->core_count);
        const float weight = depth <= 0 ? 1 : depth < volume->melt_reach
            ? 1 - depth / volume->melt_reach : 0;
        amount = fluid_max(amount, weight * melt->strength);
    }
    return amount;
}

Clay_Color Focal_FluidGlassVolume_composite(const struct Focal_FluidGlassLook *look,
                                            Clay_Color base, float shade, float glow)
{
    const float light = unit(glow);
    const float shadow = unit(shade) * (1 - light);
    const float fill = (base.a / 255) * (1 - light - shadow);
    const float alpha = light + shadow + fill;
    if (alpha <= 0) return base;
    const Clay_Color s = look->shade_color, g = look->shine_color;
    return (Clay_Color){
        (base.r * fill + s.r * shadow + g.r * light) / alpha,
        (base.g * fill + s.g * shadow + g.g * light) / alpha,
        (base.b * fill + s.b * shadow + g.b * light) / alpha,
        alpha * 255,
    };
}

static Clay_Color volume_at(const struct Focal_FluidGlassVolume *volume,
                            const struct Focal_FluidNearest *edge, float x, float y)
{
    const struct Focal_FluidBlob *blob = volume->blob;
    const struct Focal_FluidGlassLook *look = volume->look;
    if (edge->distance >= volume->reach) return look->fill;
    const float depth = edge->inside ? edge->distance : 0;
    const float wx = edge->normal_x * edge->normal_x, wy = edge->normal_y * edge->normal_y;
    const float ends = wx * look->ends * falloff(volume, depth, look->reach);
    const float rows = wy * look->rows * falloff(volume, depth, look->rows_reach);
    float shade = 1 - (1 - ends) * (1 - rows);
    float glow = wy * (edge->normal_y < 0 ? 1 : 0.6f) * glow_at(volume, depth);

    /* Away from a join the underlying pane supplies the box's falloffs.
     * Once a side melts, its former boundary lies at least as deep as the
     * real outline. The neck itself is shaded by the contour. */
    const struct Focal_FluidShape *pane = blob->shapes;
    if (blob->shape_count != 1) {
        float deepest = FLUID_INFINITY;
        pane = 0;
        for (unsigned int i = 0; i < blob->shape_count; ++i) {
            const struct Focal_FluidShape *shape = &blob->shapes[i];
            const float d = Focal_FluidRoundedBox(x, y, (struct Focal_FluidBox){
                shape->x, shape->y, shape->width, shape->height, shape->radius,
            });
            if (d < deepest) {
                pane = shape;
                deepest = d;
            }
        }
        if (deepest > 0 && edge->inside) pane = 0;
    }

    if (pane) {
        const float melt = melt_at(volume, x, y);
        const float left = x - pane->x, right = pane->width - left;
        const float top = y - pane->y, bottom = pane->height - top;
        const float dx = fluid_max(fluid_min(left, right), depth);
        const float dy = fluid_max(fluid_min(top, bottom), depth);
        const float sx = dx < pane->width * 0.5f ? look->ends * falloff(volume, dx, look->reach) : 0;
        const float sy = dy < pane->height * 0.5f ? look->rows * falloff(volume, dy, look->rows_reach) : 0;
        const float box_shade = 1 - (1 - sx) * (1 - sy);
        const float gt = fluid_max(top, depth), gb = fluid_max(bottom, depth);
        const float box_glow = gt < look->glow_size ? glow_at(volume, gt) : 0.6f * glow_at(volume, gb);
        shade = box_shade + (shade - box_shade) * melt;
        glow = box_glow + (glow - box_glow) * melt;
    }
    return Focal_FluidGlassVolume_composite(look, look->fill, shade, glow);
}

Clay_Color Focal_FluidGlassVolume_color(const struct Focal_FluidGlassVolume *volume,
                                        float x, float y)
{
    if (!volume->reach || !volume->blob->edge_count) return volume->look->fill;
    struct Focal_FluidNearest edge;
    Focal_FluidGlassVolume_nearest(volume, x, y, &edge);
    return volume_at(volume, &edge, x, y);
}

Clay_Color Focal_FluidGlassVolume_edgeColor(const struct Focal_FluidGlassVolume *volume,
                                            const struct Focal_FluidNearest *edge, float x, float y)
{
    const struct Focal_FluidGlassLook *look = volume->look;
    const float distance = edge->inside ? -edge->distance : edge->distance;
    const float nx = edge->normal_x, ny = edge->normal_y;
    const float narrow = fluid_min(fluid_abs(nx), fluid_abs(ny));
    float inside, inset, outset;
    if (narrow == 0) {
        inside = unit(0.5f - distance);
        inset = unit(0.5f - distance - look->hair * fluid_abs(ny));
        outset = unit(0.5f - distance + look->hair);
    } else {
        const Focal_RimAngle angle = Focal_rimAngle(nx, ny);
        inside = Focal_rimCoverage(distance, angle);
        inset = Focal_rimCoverage(distance + look->hair * fluid_abs(ny), angle);
        outset = Focal_rimCoverage(distance - look->hair, angle);
    }
    const float rim = inside - inset, outside = outset - inside;
    const Clay_Color base = volume_at(volume, edge, x, y);
    const Clay_Color shine = look->shine_color;
    const float rim_alpha = unit((ny < 0 ? look->rim_top : look->rim_bottom) * look->depth_scale);
    const float glow = rim * rim_alpha * shine.a / 255;
    const float fill = (inside - glow) * base.a / 255;
    const float shade = outside * look->edge;
    const float alpha = glow + fill + shade;
    if (alpha <= 0) return (Clay_Color){0};
    return (Clay_Color){
        (glow * shine.r + fill * base.r + shade * look->shade_color.r) / alpha,
        (glow * shine.g + fill * base.g + shade * look->shade_color.g) / alpha,
        (glow * shine.b + fill * base.b + shade * look->shade_color.b) / alpha,
        alpha * 255,
    };
}

#ifndef FOCAL_FLUID_GLASS_VOLUME_H
#define FOCAL_FLUID_GLASS_VOLUME_H

#include "Blob.h"
#include "Glass.h"

#define FOCAL_FLUID_GLASS_VOLUME_STEPS 64u

/* All coordinates are local to the Blob. A component supplies placement and
 * the resolved material, then samples the same field along its fill spans. */
struct Focal_FluidGlassVolume {
    const struct Focal_FluidBlob *blob;
    const struct Focal_FluidGlassLook *look;
    float falloff[FOCAL_FLUID_GLASS_VOLUME_STEPS + 1];
    float reach, glow, melt_reach, fillet_diameter;
};

void Focal_FluidGlassVolume_init(struct Focal_FluidGlassVolume *volume,
                                 const struct Focal_FluidBlob *blob,
                                 const struct Focal_FluidGlassLook *look);

/* Sample an intact pane directly where the rolling fillet cannot reach.
 * Near the join the solved contour supplies the distance and normal. */
void Focal_FluidGlassVolume_nearest(const struct Focal_FluidGlassVolume *volume,
                                    float x, float y, struct Focal_FluidNearest *edge);

/* Glow over shade over the given base, as straight RGBA. Use a transparent
 * base when the renderer has already painted the fill and backdrop. */
Clay_Color Focal_FluidGlassVolume_composite(const struct Focal_FluidGlassLook *look,
                                            Clay_Color base, float shade, float glow);

/* The fill with shade and glow applied, as straight RGBA. The caller clips
 * it to the outline. Far from the outline, returns the unmodified fill. */
Clay_Color Focal_FluidGlassVolume_color(const struct Focal_FluidGlassVolume *volume,
                                        float x, float y);

/* Material integrated over a boundary pixel, including the inset glint
 * and exterior hairline. Reuses the exact nearest edge found by the scan. */
Clay_Color Focal_FluidGlassVolume_edgeColor(const struct Focal_FluidGlassVolume *volume,
                                            const struct Focal_FluidNearest *edge, float x, float y);

#endif

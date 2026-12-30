#ifndef FOCAL_EFFECTS_FILTERS_H
#define FOCAL_EFFECTS_FILTERS_H

#include "focal_effects_payloads.h"

struct Focal_EffectsEdgeFade {
    float start, end, extent, strength;
    uint8_t horizontal;
};

/* Set one filter on the live layer named by id. Effects owns its parameters
 * until the layer is removed or its filter is replaced. Zero radius or a null
 * descriptor clears that effect when it is the layer's current filter. */
int Focal_Effects_foregroundBlur(struct Focal_LayerTree *tree, uint32_t id, float radius);
int Focal_Effects_edgeFade(struct Focal_LayerTree *tree, uint32_t id,
                          const struct Focal_EffectsEdgeFade *fade);
int Focal_Effects_cornerClip(struct Focal_LayerTree *tree, uint32_t id,
                            const struct Focal_EffectsCorner *corner);
int Focal_Effects_canClipCorners(void);
int Focal_Effects_registerFilters(void);

#endif

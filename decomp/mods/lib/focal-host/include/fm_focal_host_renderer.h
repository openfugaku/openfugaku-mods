#ifndef FM_FOCAL_HOST_RENDERER_H
#define FM_FOCAL_HOST_RENDERER_H

/* The host's GL renderer, the frames provider of every generation with a GPU
 * layer (FM_FOCAL_CAPABILITY_GPU_LAYER). */
#include "fm_focal_host_frame.h"

/* The renderer's display. */
struct FM_GLDisplay *FM_FocalRenderer_glDisplay(void);

/* Draw: build releases the tree before submit or export. */
int FM_FocalRenderer_build(void *, struct FM_GLDamage *);
void FM_FocalRenderer_submit(void *, unsigned int now);

/* The most recent presentation lacked a glyph or icon. */
extern volatile unsigned int FM_FocalRenderer_presentedAssetsPending;

/* Prepare vector `id` at `size` px soon, for artwork a view draws only after
 * a later interaction (the option popup's icons): one frame after the
 * current one, so the frame on screen is not delayed. Call from a component
 * during a frame. */
void FM_FocalRenderer_planVector(unsigned int id, unsigned int size);
/* Like FM_FocalRenderer_planVector for artwork drawn at a fixed width by height
 * (a diagram larger than the icon atlas). */
void FM_FocalRenderer_planSizedVector(unsigned int id, unsigned int width, unsigned int height);
/* Cached glyph ink bounds for icon alignment; 0 when metrics are pending. */
int FM_FocalRenderer_glyphBounds(unsigned int code, unsigned int size,
                                 int *left, unsigned int *width);

#endif

#ifndef FOCAL_LAYER_GL_OCCLUSION_H
#define FOCAL_LAYER_GL_OCCLUSION_H

#include "focal_layer_gl.h"
#include "fm_gl_display.h"

#define FOCAL_LAYER_GL_OCCLUDERS 64u
#define FOCAL_LAYER_GL_VISIBLE_RECTS 32u

struct Focal_LayerGLOcclusion {
    struct {
        struct FM_Rect bounds;
        unsigned int quad;
    } covers[FOCAL_LAYER_GL_OCCLUDERS];
    unsigned int count;
};

/* Covers are the batch's opaque layer boxes and its uniform, fully opaque
 * solid tiles of at least 1/64 of the screen, ordered latest quad first. */
void Focal_LayerGLOcclusion_init(struct Focal_LayerGLOcclusion *occlusion,
    const struct Focal_LayerGL *batch, int width, int height);
/* Subtract the covers of quads at or after `after` from a rectangle. Overflow
 * conservatively returns the original rectangle, preserving every pixel. */
unsigned int Focal_LayerGL_visible(const struct Focal_LayerGLOcclusion *occlusion,
    unsigned int after, const struct FM_Rect *bounds,
    struct FM_Rect out[FOCAL_LAYER_GL_VISIBLE_RECTS]);
/* The damage that still needs a clear before drawing. If it would take more
 * rectangles than fit, preserve the original damage. An empty result also
 * means the whole frame can skip the resolve to straight alpha. */
unsigned int Focal_LayerGL_uncoveredDamage(const struct Focal_LayerGLOcclusion *occlusion,
    const struct Focal_LayerGL *batch,
    int width, int height, const struct FM_GLDamage *damage,
    struct FM_Rect out[FM_GL_DAMAGE_RECTS]);

int Focal_LayerGL_coversDamageWith(const struct Focal_LayerGLOcclusion *occlusion,
                                   const struct Focal_LayerGL *batch, int width, int height,
                                   const struct FM_GLDamage *damage);
int Focal_LayerGL_coversDamage(const struct Focal_LayerGL *batch, int width, int height,
                               const struct FM_GLDamage *damage);
/* Fill `damage`'s resolve list with the damaged pixels that can still hold
 * premultiplied color, given a batch that has not drawn yet. Sets
 * resolve_known when it could classify every item; otherwise the display
 * keeps converting the whole damage. Never drops a pixel: a list that does
 * not fit is grown. */
int Focal_LayerGL_resolveDamageWith(const struct Focal_LayerGLOcclusion *occlusion,
                                    const struct Focal_LayerGL *batch, int width, int height,
                                    struct FM_GLDamage *damage);
int Focal_LayerGL_resolveDamage(const struct Focal_LayerGL *batch, int width, int height,
                                struct FM_GLDamage *damage);

#endif

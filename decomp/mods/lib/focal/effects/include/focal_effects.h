#ifndef FOCAL_EFFECTS_H
#define FOCAL_EFFECTS_H

#include "focal_layer_gl_drawer.h"

#ifndef FOCAL_EFFECTS_MESH_VERTICES
#define FOCAL_EFFECTS_MESH_VERTICES 2048
#endif
#ifndef FOCAL_EFFECTS_MESH_INDICES
#define FOCAL_EFFECTS_MESH_INDICES 4096
#endif

struct Focal_EffectsFadeRamp {
    float first, last, start, end, strength;
    unsigned char axis; /* 0 horizontal, 1 vertical, in screen coordinates */
};
struct Focal_BackdropCorners {
    float x[4], y[4]; /* Transformed semi-axes in screen pixels. */
};
struct Focal_LayerGLCornerClip {
    short box[4], clip[4], radii[4]; /* radii in layer-local subpixels */
    float scale_x, scale_y, exponent;
};
struct Focal_EffectsBlur {
    float sigma_x, sigma_y, opacity;
    short clip[4];
};
struct Focal_EffectsDrawerIDs {
    int backdrop, corner, mesh, blur;
};
extern struct Focal_EffectsDrawerIDs Focal_Effects_drawers;
int Focal_Effects_register(void);
void Focal_Effects_setBlurFourTaps(int (*draw)(int x, int y, int w, int h, int tw, int th,
                                              int dst_x, int dst_y, int dst_w, int dst_h, float dx, float dy));

#endif

#ifndef FOCAL_EFFECTS_PAYLOADS_H
#define FOCAL_EFFECTS_PAYLOADS_H

#include "focal_effects.h"
#include "fm_gl_display.h"

int Focal_Effects_registerDrawers(const struct Focal_LayerGLCustom drawers[4]);

enum Focal_EffectsBackdropKind {
    FOCAL_EFFECTS_BACKDROP_PANE,
    FOCAL_EFFECTS_BACKDROP_GROUP,
    FOCAL_EFFECTS_BACKDROP_END,
};

#define FOCAL_EFFECTS_THUMB_REFRACTION 0x80u
#define FOCAL_EFFECTS_MESH_BACKDROP_MASK 1u

struct Focal_EffectsBackdrop {
    float radii[4];
    uint32_t param; /* quality loss, quarter-pixel blur, and saturation in sixteenths */
    uint8_t refraction, kind;
    uint16_t reserved;
};

struct Focal_EffectsBackdropFrame {
    struct Focal_BackdropCorners corners;
    float edge_offset[4];
    short box[4], scissor[4];
    float opacity;
    uint32_t param;
    unsigned char refraction, kind;
};

struct Focal_EffectsCorner {
    float radii[4], exponent;
};

/* Authored mesh vertices are in element-local pixels. */
struct Focal_EffectsMeshVertex {
    float x, y;
    uint8_t r, g, b, a;
};

/* The custom payload stores counts followed by packed vertices and indices.
 * Element-local subpixels keep the retained geometry at eight bytes per vertex. */
struct Focal_EffectsPackedMeshVertex {
    int16_t x, y;
    uint8_t r, g, b, a;
};

struct Focal_EffectsMesh {
    uint16_t vertex_count, index_count;
    uint32_t flags;
};

struct Focal_EffectsMeshStorage {
    struct Focal_LayerGLVertex vertices[FOCAL_EFFECTS_MESH_VERTICES];
    unsigned short indices[FOCAL_EFFECTS_MESH_INDICES];
};

struct Focal_EffectsMeshGeometry {
    struct Focal_LayerGLVertex *vertices;
    unsigned short *indices;
    unsigned int vertex_count, index_count;
};

int Focal_Effects_resolveBackdrop(const struct Focal_LayerGLCustomFrame *frame,
                                  struct Focal_EffectsBackdropFrame *backdrop);
int Focal_Effects_resolveCorner(const struct Focal_LayerGLCustomFrame *frame,
                                struct Focal_LayerGLCornerClip *corner);
unsigned int Focal_Effects_layerEndSpan(const struct Focal_LayerGL *batch, unsigned int start);
unsigned int Focal_Effects_backdropEndSpan(const struct Focal_LayerGL *batch, unsigned int start);
const struct Focal_LayerGLCustomFrame *Focal_Effects_meshFrame(
    const struct Focal_LayerGL *batch, unsigned int span_index, uint32_t *flags);
/* The caller supplies buffers of FOCAL_EFFECTS_MESH_VERTICES and
 * FOCAL_EFFECTS_MESH_INDICES elements. Success may return empty geometry. */
int Focal_Effects_meshGeometry(const struct Focal_LayerGLCustomFrame *frame,
                              struct Focal_EffectsMeshGeometry *geometry);

/* Layout bounds of visible paint between the filter's brackets. */
struct FM_Rect Focal_Effects_contentBounds(const struct Focal_LayerGLCustomFrame *);
void Focal_Effects_cornerRadii(const struct Focal_LayerGLCornerClip *,
                               struct Focal_BackdropCorners *);

struct Focal_EffectsBlurPass {
    int width, height;
    float dx, dy;
};

#define FOCAL_EFFECTS_BLUR_PASSES 10
unsigned int Focal_Effects_blurPlan(int width, int height, float sigma_x, float sigma_y,
                                    struct Focal_EffectsBlurPass passes[FOCAL_EFFECTS_BLUR_PASSES]);

#endif

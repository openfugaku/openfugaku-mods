#ifndef FOCAL_LAYER_GL_DRAWER_H
#define FOCAL_LAYER_GL_DRAWER_H

#include <stdint.h>

#define FOCAL_LAYER_GL_CUSTOM_TEXTURE 0xffffu

#define FOCAL_LAYER_GL_LAYER_DEPTH 16

struct Focal_LayerGLVertex {
    short x, y, u, v; /* 12 bytes; u,v are atlas texels. */
    union {
        unsigned char rgba[4];
        uint32_t paint; /* Packed RGBA for the little-endian vertex buffer. */
    };
};

struct Focal_LayerGLSpan {
    unsigned short first, count, texture; /* 0 shape, glyph pages, then vector pages. */
    short clip[4]; /* x0,y0,x1,y1; top-left origin, exclusive. */
};

struct Focal_LayerGLWorkload {
    unsigned int draw_calls, filled_pixels, blended_pixels, texture_bytes, glyph_bytes;
};

struct Focal_LayerGL;
struct Focal_LayerGLFilter;
struct Focal_LayerGLCustomFrame {
    short box[4], scissor[4];
    float x, y, scale_x, scale_y; /* Element-local pixels to the draw target. */
    float local_width, local_height, opacity;
    /* What the layer's dim leaves of a color, 1 to 0. A drawer registered
     * with `dims` multiplies the colors it draws by it. */
    float light;
    int width, height;
    struct Focal_LayerGL *batch;
    const void *payload; /* In the batch's block until the next build. */
    uint32_t payload_size;
    const struct Focal_LayerGLFilter *split_filter;
    const void *split_state;
    unsigned short span;
    unsigned char layer_end; /* Closing draw of a layer-scoped item. */
};

/* Payload used by the numeric custom component and image slots. */
struct Focal_LayerGLCustomValues {
    uint32_t value, param;
};

static inline struct Focal_LayerGLCustomValues Focal_LayerGL_readValues(
    const struct Focal_LayerGLCustomFrame *frame)
{
    struct Focal_LayerGLCustomValues values = {0};
    if (frame->payload && frame->payload_size == sizeof values)
        __builtin_memcpy(&values, frame->payload, sizeof values);
    return values;
}

struct Focal_LayerGLCommand {
    struct Focal_LayerGLCustomFrame frame;
    uint32_t id;
};

struct Focal_LayerGLCustom {
    int (*create)(void *context);
    int (*draw)(void *context, const struct Focal_LayerGLCustomFrame *frame); /* -1 fails the frame. */
    void (*destroy)(void *context, const void *owner);
    void *context;
    /* Set by a drawer that multiplies the red, green and blue it draws by
     * frame->light. A page that holds one that does not is darkened by a
     * black layer over it instead (Focal_Layer_canDim). */
    unsigned char dims;
};

struct Focal_LayerTree;
typedef int (*Focal_LayerGLQuadSink)(void *context,
                                      const struct Focal_LayerGLVertex vertices[4]);

struct Focal_LayerGLFilterInput {
    const struct Focal_LayerTree *tree;
    uint32_t layer_id;
    /* Begin may tighten the frame scissor for its subtree. */
    struct Focal_LayerGLCustomFrame *frame;
    const short *ancestor_clip;
};

struct Focal_LayerGLFilterOutput {
    uint32_t drawer, payload_size; /* A splitting filter may omit its drawer. */
    const void *payload, *state;
};

/* Begin returns 1 for an active filter, 0 for an empty one, or -1 on error.
 * Storage reserved by begin lives through all draws of this batch. An inner
 * filter receives the nearest enclosing state of the same kind. */
struct Focal_LayerGLFilter {
    int (*begin)(const struct Focal_LayerGLFilterInput *, const void *inherited,
                 struct Focal_LayerGLFilterOutput *);
    int (*split_quad)(const void *state, const struct Focal_LayerGLVertex vertices[4],
                      const short clip[4], int across, Focal_LayerGLQuadSink emit, void *context);
    unsigned char isolate_opacity;
};

/* Drawers start disabled. Register before building the first frame.
 * A descriptor without a GL callback reserves an ID for another renderer. */
int Focal_LayerGL_registerCustom(const struct Focal_LayerGLCustom *custom);
/* A bit per enabled drawer registered without `dims`, for the layout hooks
 * (Focal_LayerLayoutHooks.undimmed_drawers). */
extern volatile uint32_t Focal_LayerGL_undimmedDrawers;
int Focal_LayerGL_registerEnabledCustom(const struct Focal_LayerGLCustom *custom);
void Focal_LayerGL_customEnable(int id, int enabled);
int Focal_LayerGL_registerFilter(const struct Focal_LayerGLFilter *filter);
const struct Focal_LayerGLFilter *Focal_LayerGL_filter(uint8_t id);
int Focal_LayerGL_splitQuad(const struct Focal_LayerGLCustomFrame *frame,
                            const struct Focal_LayerGLVertex vertices[4],
                            Focal_LayerGLQuadSink emit, void *context);

#endif

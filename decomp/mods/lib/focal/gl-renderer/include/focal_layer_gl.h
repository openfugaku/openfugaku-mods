#ifndef FOCAL_LAYER_GL_H
#define FOCAL_LAYER_GL_H

#include "../../layer/include/focal_layer_tree.h"
#include "focal_layer_gl_drawer.h"
#include "fm_gl_display.h"

struct Focal_GLTarget {
    unsigned int framebuffer;
    struct FM_Rect box; /* Layout bounds of the entire framebuffer. */
};

/* Push binds the framebuffer and returns -1 on overflow. Pop binds its parent
 * or the screen. The vector atlases are borrowed while submitting the batch. */
int Focal_LayerGL_pushTarget(struct Focal_LayerGL *r, unsigned int framebuffer,
                            const struct FM_Rect *box);
void Focal_LayerGL_popTarget(struct Focal_LayerGL *r);
unsigned int Focal_LayerGL_texture(const struct Focal_LayerGL *r, unsigned int slot,
                                   unsigned int *size);

/* Last VGLIB draw's submitted pixel area per draw call (overdraw within the
 * submitted parts counted), not hardware fragment counters. Glyph uploads
 * count transferred alpha bytes. */
extern struct Focal_LayerGLWorkload Focal_LayerGLWorkload;

#ifndef FOCAL_LAYER_GL_QUADS
#if defined(XPP_TARGET) || defined(FOCAL_WEB_XPP)
/* The playback grid draws more quads than a menu. */
#define FOCAL_LAYER_GL_QUADS 2048
#else
#define FOCAL_LAYER_GL_QUADS 1024
#endif
#endif
#define FOCAL_LAYER_GL_SPANS 256
#define FOCAL_LAYER_GL_BLANK_LAYERS 64
#define FOCAL_LAYER_GL_SHAPES 32
#ifndef FOCAL_LAYER_GL_ATLAS
#define FOCAL_LAYER_GL_ATLAS 256
#endif
#ifndef FOCAL_LAYER_GL_RADIUS
#define FOCAL_LAYER_GL_RADIUS 64
#endif
/* Draw calls one chunk of a frame's plan holds; a frame that needs more is
 * planned and issued in chunks of this many. */
#define FOCAL_LAYER_GL_DRAWS 64
/* Opaque layers whose boxes one batch records as covers. */
#define FOCAL_LAYER_GL_LAYER_COVERS 8
#define FOCAL_LAYER_GL_CUSTOMS 16

/* Observer runs in the enabling caller's context; NULL removes it. */
void Focal_LayerGL_setCustomChanged(void (*notify)(void));
/* Where the drawers of this library take their blocks (an image's staging
 * rows). The renderer's owner names it before anything draws. */
void Focal_LayerGL_setCustomMemory(void *(*allocate)(unsigned int bytes), void (*release)(void *block));

/* Straight-alpha A,B,G,R images (image.c): `pitch` pixels per row (0 repeats
 * the first row); the revision changes whenever the pixels do. */
#ifndef FOCAL_LAYER_GL_IMAGES
#define FOCAL_LAYER_GL_IMAGES 8
#endif
/* An image's custom value: its slot in bits 0..2 and, above them, how to
 * draw it (Focal_ImageTinted): colour channels multiplied by a tint (RGB565,
 * stored inverted so that zero is white), an alpha (stored as 255 - alpha)
 * and bilinear filtering. A plain slot number draws the image as it is, so
 * a white alpha mask can be drawn in any ink by many elements at once. */
#define FOCAL_LAYER_GL_IMAGE_SLOT(value) ((value) & 7u)
#define FOCAL_LAYER_GL_IMAGE_SMOOTH (1u << 27)
static inline uint32_t Focal_LayerGL_imageValue(unsigned int slot, unsigned int red,
                                                unsigned int green, unsigned int blue,
                                                unsigned int alpha, int smooth)
{
    const uint32_t rgb = (red >> 3) << 11 | (green >> 2) << 5 | blue >> 3;
    return (slot & 7u) | (~rgb & 0xffffu) << 3 | (255u - (alpha & 255u)) << 19 |
        (smooth ? FOCAL_LAYER_GL_IMAGE_SMOOTH : 0u);
}
static inline void Focal_LayerGL_imageTint(uint32_t value, float rgba[4])
{
    const uint32_t rgb = ~(value >> 3) & 0xffffu;
    rgba[0] = (float)(rgb >> 11 & 31u) / 31.0f;
    rgba[1] = (float)(rgb >> 5 & 63u) / 63.0f;
    rgba[2] = (float)(rgb & 31u) / 31.0f;
    rgba[3] = (float)(255u - (value >> 19 & 255u)) / 255.0f;
}
struct Focal_LayerGLImage;
struct Focal_LayerGLImageLease {
    /* Called only on a texture upload. Acquire must reject retired revisions. */
    int (*acquire)(const struct Focal_LayerGLImage *image);
    void (*release)(void);
};
struct Focal_LayerGLImage {
    const uint32_t *pixels;
    unsigned int width, height, pitch, revision;
    const struct Focal_LayerGLImageLease *lease;
    /* Center in the layout box with whole scanout pixels per texel on GLES. */
    unsigned int fit_pixels;
    /* The pixels are R,G,B,A bytes already and pitch equals width: they go up
     * as they stand, with no staging copy from the heap. */
    unsigned int gl_order;
};
/* The image drawer's custom id, registered on first use; 0 when there is none. */
int Focal_LayerGL_imageDrawer(void);
/* The image drawer's custom id once registered, without registering; 0 before. */
int Focal_LayerGL_imageDrawerId(void);
/* The image a slot draws until it is set again; -1 for an image it cannot draw. */
int Focal_LayerGL_setImage(unsigned int slot, const struct Focal_LayerGLImage *image);

/* Font weights: X70_FONT_WEIGHT of a text's font (x70_glyphs.h). */
enum Focal_LayerGLFontID {
    FOCAL_LAYER_GL_FONT_REGULAR,
    FOCAL_LAYER_GL_FONT_BOLD,
    FOCAL_LAYER_GL_FONT_HEAVY, /* two pixels of horizontal emboldening */
};

#include "../../../glyphs/include/x70_glyphs.h"
#include "../../../vectors/include/x70_vectors.h"

#define FOCAL_LAYER_GL_VECTOR_TEXTURE (1 + X70_GLYPHS_PAGES) /* Base of vector pages. */



/* The screen box of an opaque layer whose composed opacity is 1, clipped as
 * its own commands are; it hides every quad before `quad`. x0,y0,x1,y1. */
struct Focal_LayerGLCover {
    short bounds[4];
    unsigned short quad;
};

/* A frame's draw plan: each draw call lists the quads (batch quads or their
 * cut parts in the vertex slots after them) it submits, in order. */
struct Focal_LayerGLItem {
    unsigned short quad, next;
};
struct Focal_LayerGLDraw {
    unsigned short texture, first, last, count, offset;
    unsigned char solid, uniform, rgba[4];
    short bounds[4], scissor[4]; /* x0,y0,x1,y1 */
    unsigned int pixels;
};

struct Focal_LayerGL {
    /* Axis-aligned quads: opposite corners at 0/2, including negative scale.
     * After `quads`, the last draw wrote the parts it cut from them, then the
     * quads it submitted, in draw-call order. The GL index buffer lists every
     * quad slot in order. */
    struct Focal_LayerGLVertex vertices[FOCAL_LAYER_GL_QUADS * 4];
    const struct Focal_GLTarget *target; /* Null selects the screen. */
    struct Focal_GLTarget targets[FOCAL_LAYER_GL_LAYER_DEPTH + 1];
    struct FM_Rect drawn_bound;
    const struct x70_vector_atlases *draw_vectors;
    void *(*allocate)(unsigned int bytes);
    void (*release)(void *block);
    void (*between_uploads)(void); /* Optional: between the parts of a large glyph upload; may sleep. */
    struct Focal_LayerGLSpan spans[FOCAL_LAYER_GL_SPANS];
    unsigned int quads, span_count;
    struct Focal_LayerGLCommand custom[FOCAL_LAYER_GL_SPANS];
    unsigned int custom_count;
    /* One retained block holds the frame's payloads and filter state. A build
     * that runs out records how much it wanted and is built again after the
     * block grows; a frame that uses none of it releases it. */
    unsigned char *custom_payloads;
    unsigned int custom_payload_size, custom_payload_capacity, custom_payload_wanted;
    unsigned char opaque_default_framebuffer;
    unsigned char raster_density; /* Texels per layout point; zero uses native 1x. */
    uint32_t custom_live, custom_failed; /* Drawer ID minus one selects a bit. */
    unsigned short viewport_width, viewport_height;
    /* 1 draws the layout natively into a larger physical viewport: quads,
     * glyphs and damage map from layout pixels to these dimensions. 0 leaves
     * every path unscaled. */
    unsigned char viewport_scale;
    /* Optional band view: layout rows [view_band_top, view_band_bottom) are
     * mapped across the viewport, the layout width (view_scale_width) across
     * its width. Zero selects the native viewport. */
    unsigned short view_scale_width, view_band_height;
    short view_band_top, view_band_bottom;
    unsigned short view_band_pixel_top, view_output_height;
    /* Optional physical GL scissor limits inside the band projection. */
    unsigned short view_scissor_bottom, view_scissor_top;
    short viewport_y;
    /* 1 draws the native (unscaled, no band) view with layout row 0 on GL
     * row 0, for a target whose first row is the top: a picture the display
     * owner turns over when it shows it. */
    unsigned char view_top_first;
    /* Image quads built without atlases, resolved after asset preparation.
     * paint_set is the stock place's colors (0 when the ID supplies them). */
    struct {
        unsigned int id, height, width, paint_set;
        unsigned short quad, span, layer, count;
        short box[4]; /* original mapped box before a filter split it */
        unsigned char split;
    }
        images[FOCAL_LAYER_GL_SPANS];
    unsigned int image_count;
    struct Focal_LayerGLCover covers[FOCAL_LAYER_GL_LAYER_COVERS];
    unsigned int cover_count;
    struct Focal_LayerGLItem items[FOCAL_LAYER_GL_QUADS];
    struct Focal_LayerGLDraw draws[FOCAL_LAYER_GL_DRAWS];
    unsigned int draw_count;
    /* The last draw submitted only planned draws (above) and clears. */
    unsigned char painted_known;
    unsigned char atlas[FOCAL_LAYER_GL_ATLAS * FOCAL_LAYER_GL_ATLAS];
    /* Cells are square, radius texels on a side. Corner cells are keyed by
     * (radius, width); shadow cells by (radius = tile size, width = falloff). */
    struct { unsigned char radius, width, kind;
#if FOCAL_LAYER_GL_ATLAS > 256
        unsigned short x, y;
#else
        unsigned char x, y;
#endif
    } shapes[FOCAL_LAYER_GL_SHAPES];
    unsigned int shape_count, shelf_x, shelf_y, shelf_height;
    unsigned int shapes_uploaded; /* Cells already copied to GL in this atlas packing. */
    unsigned char shape_atlas_full;
    unsigned int glyph_allocated, glyph_uploaded;
    unsigned int textures[1 + X70_GLYPHS_PAGES]; /* Shape atlas followed by glyph pages. */
    unsigned int buffers[2]; /* Streamed vertices and immutable quad indices. */
    /* Packed new-cell pixels, kept off the VGLIB task's render stack. */
    unsigned char shape_pixels[(FOCAL_LAYER_GL_RADIUS + 2) * (FOCAL_LAYER_GL_RADIUS + 2)];
    /* Set before a build, or NULL: text whose glyph is missing draws blank
     * space and adds the glyph here. */
    struct x70_glyph_wants *glyph_wants;
    /* After a build: the glyph pages its quads draw from (a bit per page),
     * and the glyphs it drew blank. */
    unsigned int glyph_pages, blank_glyphs;
    /* Fitting texts (X70_FONT_FIT) drawn past their clip with every glyph
     * present: labels too long even fully condensed. */
    unsigned int unfit_texts;
    /* Glyphs looked up in the atlas: a text resolves its glyphs into its
     * run (FOCAL_DL_RUN_HEADER) when its size or the atlas changed, and
     * reads them from the run on later builds. */
    unsigned int glyph_lookups;
    /* The layers that drew a blank glyph or a missing image, to draw again
     * when those arrive; overflow when more drew blanks than fit. */
    uint16_t blank_layers[FOCAL_LAYER_GL_BLANK_LAYERS];
    unsigned int blank_layer_count;
    uint8_t blank_layer_overflow;
    /* A bit for each span that can contain quads with varying corner paint. */
    uint32_t shaded_spans[(FOCAL_LAYER_GL_SPANS + 31) / 32];
};

/* Payload and filter storage comes from the session allocator. */
void Focal_LayerGL_initStorage(struct Focal_LayerGL *r);
void Focal_LayerGL_setAllocator(struct Focal_LayerGL *r,
                                void *(*allocate)(unsigned int), void (*release)(void *));
/* Quiescent session teardown, after GL destruction. Context loss alone keeps
 * this storage so the already-built batch can be uploaded into the new context. */
void Focal_LayerGL_releaseStorage(struct Focal_LayerGL *r);

/* Eight-byte-aligned storage in the frame's block, valid until the next build. */
void *Focal_LayerGL_reserveFrame(struct Focal_LayerGL *r, unsigned int bytes);
/* Grow the block to what the last build wanted; the caller builds again. */
int Focal_LayerGL_growFrame(struct Focal_LayerGL *r);

/* Snapshot custom payloads while the layer arena is owned by the builder. */
int Focal_LayerGL_copyPayload(struct Focal_LayerGL *r, struct Focal_LayerGLCustomFrame *frame,
                             const void *payload, uint32_t size);

/* Reset the batch and initialize its solid tile and shape atlas. */
void Focal_LayerGL_init(struct Focal_LayerGL *r);
/* Batch the tree from its root: each layer's items in order, an inline sublayer
 * at the FOCAL_DL_SUBLAYER item naming it, and hosted children after their
 * parent's items, in child order, each through its own maps, clip and opacity.
 * Hidden layers and their descendants are skipped. Return -1 on capacity
 * exhaustion. */
int Focal_LayerGL_build(struct Focal_LayerGL *r, const struct Focal_LayerTree *tree,
                       int width, int height, const struct x70_glyphs *glyphs,
                       const struct x70_vector_atlases *vectors);
/* With vectors == NULL, build records image descriptors instead of atlas
 * coordinates. Resolve them after preparing vectors, without reading the tree.
 * An image missing from the atlases draws nothing; returns how many did. */
int Focal_LayerGL_resolveImages(struct Focal_LayerGL *, const struct x70_vector_atlases *);
/* Create and initialize the GL alpha texture; return 0 on success. */
int Focal_LayerGL_create(struct Focal_LayerGL *r);
/* Upload prepared atlas content without submitting a visible frame. */
void Focal_LayerGL_prepare(struct Focal_LayerGL *r, struct x70_glyphs *glyphs);
/* Rasterize every retained shape, including transparent/offscreen layers. */
int Focal_LayerGL_prepareShapes(struct Focal_LayerGL *r, const struct Focal_LayerTree *tree);
/* Submit the current batch using the active GL context and the requested
 * viewport. clear_band clears the configured physical scissor after upload.
 * Return -1 when a drawer aborts the frame. */
int Focal_LayerGLDraw(struct Focal_LayerGL *r, struct x70_glyphs *glyphs,
                       const struct x70_vector_atlases *vectors, int width, int height,
                       const struct FM_GLDamage *damage, int clear_band);
/* `damage`, in layout pixels of a `width` x `height` screen, in the native
 * viewport's pixels; a copy when the batch has none. */
void Focal_LayerGL_viewportDamage(const struct Focal_LayerGL *r, int width, int height,
                                  const struct FM_GLDamage *damage, struct FM_GLDamage *out);
/* The size a draw of a `width` x `height` screen runs in: the native
 * viewport's when the batch has one, else unchanged. */
void Focal_LayerGL_drawSize(const struct Focal_LayerGL *r, int *width, int *height);
struct Focal_LayerGLOcclusion;
/* Repaint a retained target, clearing only its uncovered damage first.
 * `occlusion` is this batch's, at Focal_LayerGL_drawSize. */
int Focal_LayerGLRepaint(struct Focal_LayerGL *r, struct x70_glyphs *glyphs,
                          const struct x70_vector_atlases *vectors,
                          const struct Focal_LayerGLOcclusion *occlusion, int width, int height,
                          struct FM_GLDamage *damage);
/* After Focal_LayerGLRepaint: disjoint rectangles, in the viewport's pixels,
 * holding every pixel its draws wrote other than its transparent clears.
 * Those clears leave transparent black, which needs no alpha resolve.
 * Rectangles are widened to multiples of `tile`, a power of two.
 * Returns FM_GL_PAINTED_RECTS + 1 when the draw was not planned or was
 * scaled into its viewport. */
unsigned int Focal_LayerGL_painted(const struct Focal_LayerGL *r, unsigned int tile,
                                   struct FM_Rect out[FM_GL_PAINTED_RECTS]);
/* Delete the GL texture and clear its name. */
/* Destroy every created custom drawer; the next frame that shows one
 * creates it again. Runs with the batch's GL context current. */
void Focal_LayerGL_releaseCustom(struct Focal_LayerGL *r);
void Focal_LayerGL_releaseGlyphs(struct Focal_LayerGL *r);
void Focal_LayerGL_destroy(struct Focal_LayerGL *r);

#endif

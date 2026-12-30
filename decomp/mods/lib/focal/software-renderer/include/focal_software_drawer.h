#ifndef FOCAL_SOFTWARE_DRAWER_H
#define FOCAL_SOFTWARE_DRAWER_H

#include "../../gl-renderer/include/focal_batch_textures.h"
#include <stddef.h>

/* Shapes and vectors use linear filtering. Glyph texels stay sharp at the
 * integer positions chosen by the batch builder. */
enum Focal_TextureFormat {
    FOCAL_TEXTURE_ALPHA8,
    FOCAL_TEXTURE_RGBA8,
    FOCAL_TEXTURE_RGBA4,
};

struct Focal_BatchTexture {
    const unsigned char *pixels;
    unsigned int size;
    enum Focal_TextureFormat format;
    int linear;
};

typedef const unsigned char *(*Focal_VectorPixels)(const struct x70_vectors *cache,
                                                    unsigned int page);

static inline struct Focal_BatchTexture Focal_Batch_texture(
    const struct Focal_LayerGL *batch, const struct x70_glyphs *glyphs,
    const struct x70_vector_atlases *vectors, Focal_VectorPixels vector_pixels,
    unsigned int texture)
{
    struct Focal_BatchTexture page = {
        .size = Focal_Batch_textureSize(texture, vectors),
        .format = FOCAL_TEXTURE_ALPHA8,
        .linear = texture == 0 || texture >= FOCAL_LAYER_GL_VECTOR_TEXTURE,
    };
    if (!texture) page.pixels = batch->atlas;
    else if (texture < FOCAL_LAYER_GL_VECTOR_TEXTURE) {
        if (glyphs) page.pixels = glyphs->pages[texture - 1];
    } else if (page.size && vector_pixels) {
        unsigned int slot = texture - FOCAL_LAYER_GL_VECTOR_TEXTURE;
        const struct x70_vectors *cache = x70_vector_atlas(vectors, slot);
        page.pixels = vector_pixels(cache, slot % X70_VECTORS_PAGES);
        if (cache->format == X70_VECTORS_RGBA8) page.format = FOCAL_TEXTURE_RGBA8;
        if (cache->format == X70_VECTORS_RGBA4) page.format = FOCAL_TEXTURE_RGBA4;
    }
    return page;
}

void Focal_Software_drawQuad(const struct Focal_LayerGLVertex *vertices, const short clip[4],
                             const struct Focal_BatchTexture *texture, int shape,
                             unsigned char *pixels, int width, int height);

/* A software drawer sees premultiplied RGBA8. Its frame state is private to
 * this invocation of Focal_Software_draw and is released even on draw failure. */
struct Focal_SoftwareDrawContext {
    const struct x70_glyphs *glyphs;
    const struct x70_vector_atlases *vectors;
    Focal_VectorPixels vector_pixels;
    size_t length;
    unsigned char **target;
    void **state;
};

struct Focal_SoftwareDrawer {
    int (*draw)(const struct Focal_LayerGLCustomFrame *frame,
                const struct Focal_SoftwareDrawContext *context);
    void (*release)(const struct Focal_LayerGLCustomFrame *frame, void *state);
};

/* Associate a software drawer with a registered command ID before drawing. */
int Focal_Software_setDrawer(int id, const struct Focal_SoftwareDrawer *drawer);

static inline int Focal_Software_min(int a, int b) { return a < b ? a : b; }
static inline int Focal_Software_max(int a, int b) { return a > b ? a : b; }
static inline unsigned int Focal_Software_roundedByte(unsigned int product) { return (product + 127u) / 255u; }

#endif

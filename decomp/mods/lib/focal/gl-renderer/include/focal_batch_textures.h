#ifndef FOCAL_BATCH_TEXTURES_H
#define FOCAL_BATCH_TEXTURES_H

#include "focal_layer_gl.h"

/* Resolve the same texture slots used by the camera, whose vector pixels
 * already live on the GPU. CPU-backed atlases supply their own page lookup. */
static inline unsigned int Focal_Batch_textureSize(
    unsigned int texture, const struct x70_vector_atlases *vectors)
{
    if (!texture) return FOCAL_LAYER_GL_ATLAS;
    if (texture < FOCAL_LAYER_GL_VECTOR_TEXTURE) return X70_GLYPHS_PAGE;
    const struct x70_vectors *cache = x70_vector_atlas(
        vectors, texture - FOCAL_LAYER_GL_VECTOR_TEXTURE);
    return cache ? cache->page_size : 0;
}

/* Both GL backends submit the same two triangles per quad. */
static inline void Focal_Batch_quadIndices(unsigned short *indices, unsigned int quad)
{
    unsigned int first = quad * 4u;
    indices[0] = indices[3] = (unsigned short)first;
    indices[1] = (unsigned short)(first + 1u);
    indices[2] = indices[4] = (unsigned short)(first + 2u);
    indices[5] = (unsigned short)(first + 3u);
}

#endif

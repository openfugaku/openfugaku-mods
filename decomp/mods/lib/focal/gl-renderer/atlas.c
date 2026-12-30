#include "api.h"
#include "atlas.h"
#include "focal_layer_gl.h"
#include "x70_gles.h"
#include <string.h>

void Focal_LayerGL_uploadShapes(struct Focal_LayerGL *batch)
{
    int alignment;
    if (batch->shapes_uploaded == batch->shape_count) return;
    gles_bind_texture(GL_TEXTURE_2D, batch->textures[0]);
    gles_get_integer(GL_UNPACK_ALIGNMENT, &alignment);
    gles_pixel_store(GL_UNPACK_ALIGNMENT, 1);
    while (batch->shapes_uploaded < batch->shape_count) {
        unsigned int index = batch->shapes_uploaded, row;
        unsigned int radius = batch->shapes[index].radius + 2u;
        unsigned int x = batch->shapes[index].x - 1u, y = batch->shapes[index].y - 1u;
        /* GLES 1.1 has no row-length unpack state. Pack just this immutable
         * cell, including odd-width radii, instead of uploading the 128^2 atlas.
         * Driver texture upload (0xbbb264) copies these CPU-owned bytes. */
        for (row = 0; row < radius; ++row)
            memcpy(batch->shape_pixels + row * radius,
                   batch->atlas + (y + row) * FOCAL_LAYER_GL_ATLAS + x, radius);
        gles_tex_sub_image2d(GL_TEXTURE_2D, 0, (int)x, (int)y, radius, radius,
                             GL_ALPHA, GL_UNSIGNED_BYTE, batch->shape_pixels);
        ++batch->shapes_uploaded;
        Focal_LayerGLWorkload.texture_bytes += radius * radius;
    }
    gles_pixel_store(GL_UNPACK_ALIGNMENT, alignment);
}

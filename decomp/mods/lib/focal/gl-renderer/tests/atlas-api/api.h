#ifndef LAYER_GL_ATLAS_TEST_API_H
#define LAYER_GL_ATLAS_TEST_API_H

void gles_bind_texture(unsigned int target, unsigned int texture);
void gles_get_integer(unsigned int parameter, int *value);
void gles_pixel_store(unsigned int parameter, unsigned int alignment);
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y,
    int width, int height, unsigned int format, unsigned int type, const void *pixels);

#endif

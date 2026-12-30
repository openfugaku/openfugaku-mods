#ifndef LAYER_GL_DRAW_TEST_API_H
#define LAYER_GL_DRAW_TEST_API_H

#include <stddef.h>

void gles_active_texture(unsigned int texture);
void gles_get_integer(unsigned int parameter, int *output);
void gles_pixel_store(unsigned int parameter, unsigned int alignment);
void gles_color_mask(unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha);
void gles_blend_equation(unsigned int mode);
void gles_shade_model(unsigned int model);
void gles_gen_textures(int count, unsigned int *textures);
void gles_delete_textures(int count, const unsigned int *textures);
void gles_bind_texture(unsigned int target, unsigned int texture);
void gles_tex_parameter_integer_scalar(unsigned int target,
    unsigned int parameter, int value);
void gles_tex_image2d(unsigned int target, int level, int internal_format,
    int width, int height, int border, unsigned int format,
    unsigned int type, const void *pixels);
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y,
    int width, int height, unsigned int format, unsigned int type,
    const void *pixels);
void gles_gen_buffers(int count, unsigned int *buffers);
void gles_delete_buffers(int count, const unsigned int *buffers);
void gles_bind_buffer(unsigned int target, unsigned int buffer);
void gles_buffer_data(unsigned int target, size_t size, const void *data,
    unsigned int usage);
void gles_buffer_sub_data(unsigned int target, size_t offset, size_t size,
    const void *data);
void gles_vertex_pointer(int size, unsigned int type, int stride,
    const void *pointer);
void gles_tex_coord_pointer(int size, unsigned int type, int stride,
    const void *pointer);
void gles_color_pointer(int size, unsigned int type, int stride,
    const void *pointer);
void gles_enable_client_state(unsigned int state);
void gles_disable_client_state(unsigned int state);
void gles_enable(unsigned int capability);
void gles_disable(unsigned int capability);
void gles_blend_func_separate(unsigned int src_rgb, unsigned int dst_rgb,
    unsigned int src_alpha, unsigned int dst_alpha);
void gles_client_active_texture(unsigned int texture);
void gles_tex_env_integer_scalar(unsigned int target, unsigned int name,
    int value);
void gles_tex_env_scalar(unsigned int target, unsigned int name, float value);
void gles_tex_env_vector(unsigned int target, unsigned int name,
    const float *values);
void gles_tex_env_integer_vector(unsigned int target, unsigned int name,
    const int *values);
void gles_viewport(int x, int y, int width, int height);
void gles_matrix_mode(unsigned int mode);
void gles_load_identity(void);
void gles_ortho_float(float left, float right, float bottom, float top,
    float near_value, float far_value);
void gles_scale_float(float x, float y, float z);
void gles_translate_float(float x, float y, float z);
void gles_color4_float(float red, float green, float blue, float alpha);
void gles_clear_color_float(float red, float green, float blue, float alpha);
void gles_clear(unsigned int mask);
void gles_scissor(int x, int y, int width, int height);
void gles_draw_elements(unsigned int mode, int count, unsigned int type,
    const void *indices);
void gles_draw_arrays(unsigned int mode, int first, int count);
void gles_gen_framebuffers(int count, unsigned int *framebuffers);
void gles_delete_framebuffers(int count, const unsigned int *framebuffers);
void gles_bind_framebuffer(unsigned int target, unsigned int framebuffer);
void gles_framebuffer_texture2d(unsigned int target, unsigned int attachment,
    unsigned int texture_target, unsigned int texture, int level);
unsigned int gles_check_framebuffer_status(unsigned int target);
void gles_copy_tex_sub_image2d(unsigned int target, int level, int x_offset,
    int y_offset, int x, int y, int width, int height);

#endif

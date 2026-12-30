/* Host checks: GL calls that draw nothing. Checks that record a call
 * redirect it before including the effect source. */
#include "api.h"

void gles_active_texture(unsigned int texture)
{ (void)texture; }
void gles_get_integer(unsigned int parameter, int *output)
{ (void)parameter; (void)output; }
void gles_pixel_store(unsigned int parameter, unsigned int alignment)
{ (void)parameter; (void)alignment; }
void gles_color_mask(unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha)
{ (void)red; (void)green; (void)blue; (void)alpha; }
void gles_blend_equation(unsigned int mode)
{ (void)mode; }
void gles_shade_model(unsigned int model)
{ (void)model; }
void gles_gen_textures(int count, unsigned int *textures)
{ (void)count; (void)textures; }
void gles_delete_textures(int count, const unsigned int *textures)
{ (void)count; (void)textures; }
void gles_bind_texture(unsigned int target, unsigned int texture)
{ (void)target; (void)texture; }
void gles_tex_parameter_integer_scalar(unsigned int target, unsigned int parameter, int value)
{ (void)target; (void)parameter; (void)value; }
void gles_tex_image2d(unsigned int target, int level, int internal_format, int width, int height, int border, unsigned int format, unsigned int type, const void *pixels)
{ (void)target; (void)level; (void)internal_format; (void)width; (void)height; (void)border; (void)format; (void)type; (void)pixels; }
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y, int width, int height, unsigned int format, unsigned int type, const void *pixels)
{ (void)target; (void)level; (void)x; (void)y; (void)width; (void)height; (void)format; (void)type; (void)pixels; }
void gles_gen_buffers(int count, unsigned int *buffers)
{ (void)count; (void)buffers; }
void gles_delete_buffers(int count, const unsigned int *buffers)
{ (void)count; (void)buffers; }
void gles_bind_buffer(unsigned int target, unsigned int buffer)
{ (void)target; (void)buffer; }
void gles_buffer_data(unsigned int target, size_t size, const void *data, unsigned int usage)
{ (void)target; (void)size; (void)data; (void)usage; }
void gles_buffer_sub_data(unsigned int target, size_t offset, size_t size, const void *data)
{ (void)target; (void)offset; (void)size; (void)data; }
void gles_vertex_pointer(int size, unsigned int type, int stride, const void *pointer)
{ (void)size; (void)type; (void)stride; (void)pointer; }
void gles_tex_coord_pointer(int size, unsigned int type, int stride, const void *pointer)
{ (void)size; (void)type; (void)stride; (void)pointer; }
void gles_color_pointer(int size, unsigned int type, int stride, const void *pointer)
{ (void)size; (void)type; (void)stride; (void)pointer; }
void gles_enable_client_state(unsigned int state)
{ (void)state; }
void gles_disable_client_state(unsigned int state)
{ (void)state; }
void gles_enable(unsigned int capability)
{ (void)capability; }
void gles_disable(unsigned int capability)
{ (void)capability; }
void gles_blend_func_separate(unsigned int src_rgb, unsigned int dst_rgb, unsigned int src_alpha, unsigned int dst_alpha)
{ (void)src_rgb; (void)dst_rgb; (void)src_alpha; (void)dst_alpha; }
void gles_client_active_texture(unsigned int texture)
{ (void)texture; }
void gles_tex_env_integer_scalar(unsigned int target, unsigned int name, int value)
{ (void)target; (void)name; (void)value; }
void gles_tex_env_scalar(unsigned int target, unsigned int name, float value)
{ (void)target; (void)name; (void)value; }
void gles_tex_env_vector(unsigned int target, unsigned int name, const float *values)
{ (void)target; (void)name; (void)values; }
void gles_tex_env_integer_vector(unsigned int target, unsigned int name, const int *values)
{ (void)target; (void)name; (void)values; }
void gles_viewport(int x, int y, int width, int height)
{ (void)x; (void)y; (void)width; (void)height; }
void gles_matrix_mode(unsigned int mode)
{ (void)mode; }
void gles_load_identity(void)
{ }
void gles_ortho_float(float left, float right, float bottom, float top, float near_value, float far_value)
{ (void)left; (void)right; (void)bottom; (void)top; (void)near_value; (void)far_value; }
void gles_scale_float(float x, float y, float z)
{ (void)x; (void)y; (void)z; }
void gles_translate_float(float x, float y, float z)
{ (void)x; (void)y; (void)z; }
void gles_color4_float(float red, float green, float blue, float alpha)
{ (void)red; (void)green; (void)blue; (void)alpha; }
void gles_clear_color_float(float red, float green, float blue, float alpha)
{ (void)red; (void)green; (void)blue; (void)alpha; }
void gles_clear(unsigned int mask)
{ (void)mask; }
void gles_scissor(int x, int y, int width, int height)
{ (void)x; (void)y; (void)width; (void)height; }
void gles_draw_elements(unsigned int mode, int count, unsigned int type, const void *indices)
{ (void)mode; (void)count; (void)type; (void)indices; }
void gles_draw_arrays(unsigned int mode, int first, int count)
{ (void)mode; (void)first; (void)count; }
void gles_gen_framebuffers(int count, unsigned int *framebuffers)
{ (void)count; (void)framebuffers; }
void gles_delete_framebuffers(int count, const unsigned int *framebuffers)
{ (void)count; (void)framebuffers; }
void gles_bind_framebuffer(unsigned int target, unsigned int framebuffer)
{ (void)target; (void)framebuffer; }
void gles_framebuffer_texture2d(unsigned int target, unsigned int attachment, unsigned int texture_target, unsigned int texture, int level)
{ (void)target; (void)attachment; (void)texture_target; (void)texture; (void)level; }
unsigned int gles_check_framebuffer_status(unsigned int target)
{ (void)target; return 0; }
void gles_copy_tex_sub_image2d(unsigned int target, int level, int x_offset, int y_offset, int x, int y, int width, int height)
{ (void)target; (void)level; (void)x_offset; (void)y_offset; (void)x; (void)y; (void)width; (void)height; }

#ifndef FOCALIZED_HOST_TEST_API_H
#define FOCALIZED_HOST_TEST_API_H
#include "../../../lib/focal/gl-renderer/tests/draw-api/api.h"
int ui_setting_get_current_profile_value_forward(int, int);
void ui_apply_setting(unsigned int, unsigned int);
unsigned int ui_setting_current_value(unsigned int);
unsigned int ov48b_bitmap_width(unsigned int);
unsigned int ov48b_bitmap_height(unsigned int);
/* The GLES calls Line.c issues; the camera build takes these from its target's
 * generated api.h. */
void gles_bind_buffer(unsigned int target, unsigned int buffer);
void gles_enable(unsigned int capability);
void gles_disable(unsigned int capability);
void gles_vertex_pointer(int size, unsigned int type, int stride, const void *pointer);
void gles_color_pointer(int size, unsigned int type, int stride, const void *pointer);
void gles_enable_client_state(unsigned int state);
void gles_disable_client_state(unsigned int state);
void gles_draw_elements(unsigned int mode, int count, unsigned int type, const void *indices);
#endif

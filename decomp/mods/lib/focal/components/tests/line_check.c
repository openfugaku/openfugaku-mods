#include "api.h"
#include "Custom.h"
#include "Line.h"
#include "focal_layer_gl.h"
#include "focal_ui.h"
#include "x70_gles.h"
#include <string.h>

static struct Focal_LayerGLCustom custom;
static struct Focal_LayerGLCustomValues values;
static struct Focal_LayerGLCustomFrame frame = {
    .box = {61, 48, 528, 432}, .payload = &values, .payload_size = sizeof values,
};
static const char *vertex_pointer;
static int vertex_stride;
static short quad[4][2];
static int submitted;
static struct Focal_LinePoint from = {20, 10}, to = {220, 100};
static float stroke = 2;

int Focal_LayerGL_registerEnabledCustom(const struct Focal_LayerGLCustom *drawer)
{
    custom = *drawer;
    return 1;
}

void Focal_Custom(Clay_ElementId id, uint32_t drawer, uint32_t value,
                  uint32_t param, float width, float height)
{
    (void)id;
    if (drawer != 1 || width != 467 || height != 384) return;
    values = (struct Focal_LayerGLCustomValues){value, param};
}

void gles_disable(unsigned int capability) { (void)capability; }
void gles_enable(unsigned int capability) { (void)capability; }
void gles_disable_client_state(unsigned int state) { (void)state; }
void gles_enable_client_state(unsigned int state) { (void)state; }
void gles_bind_buffer(unsigned int target, unsigned int buffer)
{
    (void)target;
    (void)buffer;
}

void gles_vertex_pointer(int size, unsigned int type, int stride, const void *pointer)
{
    if (size != 2 || type != GL_SHORT) return;
    vertex_pointer = pointer;
    vertex_stride = stride;
}

void gles_color_pointer(int size, unsigned int type, int stride, const void *pointer)
{
    (void)size;
    (void)type;
    (void)stride;
    (void)pointer;
}

void gles_draw_elements(unsigned int mode, int count, unsigned int type, const void *indices)
{
    const unsigned short *index = indices;
    if (mode != GL_TRIANGLES || count != 6 || type != GL_UNSIGNED_SHORT ||
        !vertex_pointer) return;
    for (unsigned int i = 0; i < 4; ++i)
        memcpy(quad[i], vertex_pointer + i * vertex_stride, sizeof quad[i]);
    submitted = index[0] == 0 && index[1] == 1 && index[2] == 2 &&
                index[3] == 0 && index[4] == 2 && index[5] == 3;
}

void line_check_screen(const void *context)
{
    (void)context;
    FOCAL_LINE("test-line", .width = stroke, .color = {255, 255, 255, 255},
               .points = {from, to}, .count = 2,
               .box_width = 467, .box_height = 384);
}

int line_check_draw(void)
{
    submitted = 0;
    vertex_pointer = 0;
    const struct Focal_LayerGLCustomValues frame_values = Focal_LayerGL_readValues(&frame);
    if (!custom.draw || !frame_values.value) return 0;
    custom.draw(custom.context, &frame);
    const int dx = quad[1][0] - quad[0][0];
    const int dy = quad[1][1] - quad[0][1];
    const int width_x = quad[3][0] - quad[0][0];
    const int width_y = quad[3][1] - quad[0][1];
    return submitted && dx == 200 && dy == 90 && dx * width_y != dy * width_x &&
        quad[0][0] + quad[3][0] == 2 * (61 + 20) &&
        quad[0][1] + quad[3][1] == 2 * (48 + 10);
}

/* A stroke of one pixel, at a slant: each end covers one pixel across the axis
 * the line moves least along, from the point itself. */
void line_check_thin(int x1, int y1, int x2, int y2)
{
    from = (struct Focal_LinePoint){(float)x1, (float)y1};
    to = (struct Focal_LinePoint){(float)x2, (float)y2};
    stroke = 1;
}

int line_check_thin_draw(void)
{
    submitted = 0;
    vertex_pointer = 0;
    const struct Focal_LayerGLCustomValues frame_values = Focal_LayerGL_readValues(&frame);
    if (!custom.draw || !frame_values.value) return 0;
    custom.draw(custom.context, &frame);
    const float dx = to.x - from.x, dy = to.y - from.y;
    const int steep = dy * dy > dx * dx;
    for (int end = 0; end < 2; ++end) {
        const struct Focal_LinePoint at = end ? to : from;
        const short *near = quad[end], *far = quad[3 - end];
        if (near[0] != 61 + (int)at.x || near[1] != 48 + (int)at.y ||
            far[0] - near[0] != steep || far[1] - near[1] != !steep) return 0;
    }
    return submitted;
}

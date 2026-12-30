/* Straight strokes over an element (Strokes.h): one quad per stroke, drawn
 * by a custom layer from the list the pass reserved. */
#include "api.h"
#include "Strokes.h"
#include "focal_layer_gl.h"
#include "focal_layer_layout.h"
#include "focal_ui.h"
#include "x70_gles.h"
#include <stddef.h>
#include <string.h>

/* Quads submitted per draw call: six vertices each, on the UI stack. */
#define STROKES_BATCH 16

static int strokes_drawer;

static int strokes_isqrt(unsigned int square)
{
    unsigned int root = 0, bit = 1u << 30;
    while (bit > square) bit >>= 2;
    while (bit) {
        if (square >= root + bit) { square -= root + bit; root = (root >> 1) + bit; }
        else root >>= 1;
        bit >>= 2;
    }
    return (int)root;
}

/* A stroke's quad as two triangles in draw-target pixels: the line pushed
 * half its width to either side. A stroke with no length is a square. */
static void strokes_quad(float *out, const struct Focal_Stroke *stroke,
                         const struct Focal_LayerGLCustomFrame *frame)
{
    const float unit = 1.0f / FOCAL_STROKE_SUBPIXEL;
    const int dx = stroke->x1 - stroke->x0, dy = stroke->y1 - stroke->y0;
    const int length = strokes_isqrt((unsigned int)(dx * dx + dy * dy));
    const float half = (float)stroke->width * 0.5f;
    float nx = 0.0f, ny = half, ax = 0.0f, ay = 0.0f;
    if (length > 0) {
        nx = -(float)dy * half / (float)length;
        ny = (float)dx * half / (float)length;
    } else {
        ax = half;
        ay = 0.0f;
    }
    const float corner[4][2] = {
        {stroke->x0 - nx - ax, stroke->y0 - ny - ay}, {stroke->x1 - nx + ax, stroke->y1 - ny + ay},
        {stroke->x1 + nx + ax, stroke->y1 + ny + ay}, {stroke->x0 + nx - ax, stroke->y0 + ny - ay},
    };
    static const unsigned char order[6] = {0, 1, 2, 0, 2, 3};
    for (unsigned int i = 0; i < 6; ++i) {
        out[2 * i] = frame->x + corner[order[i]][0] * unit * frame->scale_x;
        out[2 * i + 1] = frame->y + corner[order[i]][1] * unit * frame->scale_y;
    }
}

static int strokes_draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    struct Focal_StrokeList list;
    float vertices[STROKES_BATCH * 12];
    (void)context;
    if (!frame->payload || frame->payload_size < sizeof list) return 0;
    memcpy(&list, frame->payload, sizeof list);
    if (!list.count || list.count > list.capacity ||
        frame->payload_size < sizeof list + list.count * sizeof(struct Focal_Stroke)) return 0;
    const struct Focal_Stroke *strokes =
        (const struct Focal_Stroke *)((const unsigned char *)frame->payload + sizeof list);
    gles_disable(GL_TEXTURE_2D);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_disable_client_state(GL_COLOR_ARRAY);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable(GL_BLEND);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    const float light = frame->light / 255.0f;
    gles_color4_float(list.color.r * light, list.color.g * light, list.color.b * light,
                      list.color.a / 255.0f * frame->opacity);
    gles_vertex_pointer(2, GL_FLOAT, 0, vertices);
    for (unsigned int first = 0; first < list.count; first += STROKES_BATCH) {
        unsigned int count = list.count - first;
        if (count > STROKES_BATCH) count = STROKES_BATCH;
        for (unsigned int i = 0; i < count; ++i) {
            struct Focal_Stroke stroke;
            memcpy(&stroke, &strokes[first + i], sizeof stroke);
            strokes_quad(&vertices[12 * i], &stroke, frame);
        }
        gles_draw_arrays(GL_TRIANGLES, 0, (int)(6 * count));
    }
    return 0;
}

struct Focal_StrokeList *Focal_StrokeList_reserve(unsigned int capacity)
{
    struct Focal_StrokeList *list;
    void *payload;
    if (!strokes_drawer) {
        strokes_drawer = Focal_LayerGL_registerEnabledCustom(&(struct Focal_LayerGLCustom){
            .draw = strokes_draw, .dims = 1,
        });
    }
    if (strokes_drawer < 1 || !capacity) return 0;
    void *custom = Focal_LayerLayout_customAllocate((uint32_t)strokes_drawer,
        (uint32_t)(sizeof *list + capacity * sizeof(struct Focal_Stroke)), &payload);
    if (!custom) return 0;
    list = payload;
    *list = (struct Focal_StrokeList){.custom = custom, .capacity = capacity};
    return list;
}

void Focal_Strokes(Clay_ElementId id, const struct Focal_StrokeList *list,
                   float width, float height, int z_index)
{
    if (!list || !list->count) return;
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = (int16_t)z_index},
        .custom = {.customData = list->custom},
    }) {}
}

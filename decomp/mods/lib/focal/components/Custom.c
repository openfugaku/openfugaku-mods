#include "Custom.h"
#include "focal_layer_layout.h"
#include "focal_layer_gl.h"

void Focal_Custom(Clay_ElementId id, uint32_t drawer, uint32_t value,
                  uint32_t param, float width, float height)
{
    const struct Focal_LayerGLCustomValues values = {value, param};
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .custom = {.customData = Focal_LayerLayout_custom(drawer, &values, sizeof values)},
    }) {}
}

/* The custom-drawer preview needs the browser's GLES emulation. */
#if FOCAL_PREVIEWS && defined(__EMSCRIPTEN__)
#include "preview/sdk_preview.h"
#include "api.h"
#include "focal_layer_gl.h"
#include "x70_gles.h"

static int preview_histogram(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    static const unsigned char levels[] = {12, 21, 40, 58, 70, 65, 53, 38, 34, 41, 49, 37, 25, 17, 10, 4};
    const struct Focal_LayerGLCustomValues values = Focal_LayerGL_readValues(frame);
    const int bins = (int)(sizeof levels / sizeof levels[0]);
    const int bin_width = (frame->box[2] - frame->box[0]) / bins;
    const int height = frame->box[3] - frame->box[1];
    float verts[16 * 12];
    int vert_count = 0;

    for (int i = 0; i < bins; ++i) {
        const float left = (float)(frame->box[0] + i * bin_width);
        const float right = left + (float)(bin_width - 2);
        const float top = (float)(frame->box[3] - levels[i] * height / 100);
        const float bottom = (float)frame->box[3];
        if (right <= left || bottom <= top) continue;
        float *v = &verts[vert_count * 2];
        v[0] = left;  v[1] = top;
        v[2] = right; v[3] = top;
        v[4] = right; v[5] = bottom;
        v[6] = left;  v[7] = top;
        v[8] = right; v[9] = bottom;
        v[10] = left; v[11] = bottom;
        vert_count += 6;
    }
    if (!vert_count) return 0;
    const float r = (float)((values.value >> 16) & 0xffu) / 255.0f;
    const float g = (float)((values.value >> 8) & 0xffu) / 255.0f;
    const float b = (float)(values.value & 0xffu) / 255.0f;
    gles_disable(GL_TEXTURE_2D);
    gles_disable(GL_BLEND);
    gles_disable_client_state(GL_COLOR_ARRAY);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gles_color4_float(r, g, b, frame->opacity);
    gles_vertex_pointer(2, GL_FLOAT, 0, verts);
    gles_draw_arrays(GL_TRIANGLES, 0, vert_count);
    return 0;
}

FOCAL_PREVIEW("Exposure histogram",
              .description = "A GLES 1.1 custom drawer paints histogram bins inside a custom element's layout bounds.", .height = 238) {
    (void)props;
    static int histogram_drawer;
    if (!histogram_drawer) {
        static const struct Focal_LayerGLCustom custom = {.draw = preview_histogram};
        histogram_drawer = Focal_LayerGL_registerEnabledCustom(&custom);
    }
    SDK_PREVIEW_PAGE(.padding = {36, 36, 22, 22}, .childGap = 12) {
        SDK_PREVIEW_LABEL("EXPOSURE HISTOGRAM");
        if (histogram_drawer > 0)
            Focal_Custom(FOCAL_ID("histogram"), (uint32_t)histogram_drawer, 0x96bff7u, 0, 576, 148);
    }
}
#endif

#include "api.h"
#include "../lib/qrcode/include/fm_qr_grid.h"
#include "focal_layer_gl.h"
#include "share.h"
#include "x70_gles.h"

#define BATCH_RECTS 32

struct qr_vertices {
    short points[BATCH_RECTS * 4][2];
    unsigned short indices[BATCH_RECTS * 6];
    unsigned int count;
};

static void flush(struct qr_vertices *batch)
{
    if (!batch->count) return;
    gles_vertex_pointer(2, GL_SHORT, 0, batch->points);
    gles_draw_elements(GL_TRIANGLES, (int)batch->count * 6,
                       GL_UNSIGNED_SHORT, batch->indices);
    batch->count = 0;
}

static void rect(struct qr_vertices *batch, int x, int y, int right, int bottom)
{
    unsigned int i = batch->count * 6, v = batch->count * 4;
    batch->points[v][0] = batch->points[v + 2][0] = (short)x;
    batch->points[v + 1][0] = batch->points[v + 3][0] = (short)right;
    batch->points[v][1] = batch->points[v + 1][1] = (short)y;
    batch->points[v + 2][1] = batch->points[v + 3][1] = (short)bottom;
    batch->indices[i] = (unsigned short)v;
    batch->indices[i + 1] = (unsigned short)(v + 1);
    batch->indices[i + 2] = (unsigned short)(v + 2);
    batch->indices[i + 3] = (unsigned short)(v + 2);
    batch->indices[i + 4] = (unsigned short)(v + 1);
    batch->indices[i + 5] = (unsigned short)(v + 3);
    if (++batch->count == BATCH_RECTS) flush(batch);
}

static int draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    struct qr_vertices batch;
    const struct Focal_LayerGLCustomValues values = Focal_LayerGL_readValues(frame);
    const uint8_t *qr = FM_RecipeQr_acquireModules(values.value);
    struct FM_QrGrid grid;
    int width = frame->box[2] - frame->box[0];
    int height = frame->box[3] - frame->box[1];
    int size, quiet, left, top;
    (void)context;
    if (!qr) return 0;
    size = FM_QrGrid_size(qr);
    grid = FM_QrGrid_fit(size, width, height, FM_QR_QUIET_MODULES);
    if (grid.scale < 1) {
        FM_RecipeQr_releaseModules();
        return 0;
    }
    quiet = FM_QR_QUIET_MODULES * grid.scale;
    left = frame->box[2] - grid.side - quiet;
    top = frame->box[1] + grid.y;
    batch.count = 0;

    gles_disable(GL_TEXTURE_2D);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_disable_client_state(GL_COLOR_ARRAY);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gles_color4_float(1.0f, 1.0f, 1.0f, frame->opacity);
    rect(&batch, left - quiet, top - quiet, left + grid.side + quiet,
         top + grid.side + quiet);
    flush(&batch);

    gles_color4_float(0.0f, 0.0f, 0.0f, frame->opacity);
    for (int row = 0; row < size; ++row) {
        for (int start = 0; start < size;) {
            int end = FM_QrGrid_runEnd(qr, start, row);
            if (FM_QrGrid_dark(qr, start, row))
                rect(&batch, left + start * grid.scale, top + row * grid.scale,
                     left + end * grid.scale, top + (row + 1) * grid.scale);
            start = end;
        }
    }
    flush(&batch);
    FM_RecipeQr_releaseModules();
    return 0;
}

int FM_RecipeQr_registerDrawer(void)
{
    const struct Focal_LayerGLCustom custom = { .draw = draw };
    int id = Focal_LayerGL_registerEnabledCustom(&custom);
    return id;
}

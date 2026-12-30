#include "render_frame.h"
#include "api.h"
#include "focal_software_renderer.h"
#include "x70_gles.h"

#include <stdlib.h>
#include <string.h>

extern void focal_web_parity_result(int image, const void *bytes, unsigned int size);

static int is_builtin_effect_id(uint32_t id, const struct Focal_EffectsDrawerIDs *effects)
{
    if ((effects->backdrop > 0 && id == (uint32_t)effects->backdrop) ||
        (effects->corner > 0 && id == (uint32_t)effects->corner) ||
        (effects->mesh > 0 && id == (uint32_t)effects->mesh) ||
        (effects->blur > 0 && id == (uint32_t)effects->blur)) return 1;
    return 0;
}

int Focal_Test_renderCapture(const struct Focal_LayerGL *batch, const struct x70_glyphs *glyphs,
                             const struct x70_vector_atlases *atlases, Focal_VectorPixels vector_pixels,
                             int width, int height)
{
    unsigned int vector_pages = 0;
    const struct x70_vectors *vectors = atlases->cache[0];
    if (batch->quads > FOCAL_LAYER_GL_QUADS ||
        (batch->custom_payload_size && !batch->custom_payloads)) return -1;
    for (unsigned int i = 0; i < batch->span_count; ++i) {
        unsigned int texture = batch->spans[i].texture;
        if (texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) {
            if (!is_builtin_effect_id(batch->custom[batch->spans[i].first].id, &Focal_Effects_drawers)) return -1;
            continue;
        }
        if (texture < FOCAL_LAYER_GL_VECTOR_TEXTURE) continue;
        unsigned int page = texture - FOCAL_LAYER_GL_VECTOR_TEXTURE;
        if (page >= X70_VECTORS_PAGES || vectors->format != X70_VECTORS_ALPHA8) return -1;
        if (page >= vector_pages) vector_pages = page + 1;
    }
    size_t page_bytes = (size_t)vectors->page_size * vectors->page_size;
    if (vector_pages && page_bytes > SIZE_MAX / vector_pages) return -1;
    const size_t vector_bytes = page_bytes * vector_pages;
    if (vector_bytes > SIZE_MAX - sizeof(struct Focal_TestRenderFrame) ||
        batch->custom_payload_size > SIZE_MAX - sizeof(struct Focal_TestRenderFrame) - vector_bytes)
        return -1;
    size_t frame_bytes = sizeof(struct Focal_TestRenderFrame) + vector_bytes + batch->custom_payload_size;
    if (frame_bytes > UINT32_MAX) return -1;
    struct Focal_TestRenderFrame *frame = calloc(1, frame_bytes);
    size_t image_bytes = (size_t)width * height * 4;
    unsigned char *pixels = malloc(image_bytes);
    int result = -1;
    if (!frame || !pixels) goto done;
    frame->width = width;
    frame->height = height;
    frame->quads = batch->quads;
    frame->span_count = batch->span_count;
    frame->cover_count = batch->cover_count;
    frame->vector_size = vectors->page_size;
    frame->vector_pages = vector_pages;
    frame->custom_count = batch->custom_count;
    frame->custom_payload_size = batch->custom_payload_size;
    frame->effects_drawers = Focal_Effects_drawers;
    memcpy(frame->vertices, batch->vertices, batch->quads * 4u * sizeof batch->vertices[0]);
    memcpy(frame->spans, batch->spans, batch->span_count * sizeof batch->spans[0]);
    memcpy(frame->custom, batch->custom, batch->custom_count * sizeof batch->custom[0]);
    for (unsigned int i = 0; i < frame->custom_count; ++i) {
        struct Focal_LayerGLCustomFrame *custom = &frame->custom[i].frame;
        if (custom->payload_size) {
            const size_t offset = (const unsigned char *)custom->payload - batch->custom_payloads;
            if (offset > batch->custom_payload_size ||
                custom->payload_size > batch->custom_payload_size - offset) goto done;
            frame->payload_offsets[i] = (unsigned int)offset;
        }
        frame->split_offsets[i] = UINT32_MAX;
        if (custom->split_filter) {
            const struct Focal_EffectsFadeProfile *profile = Focal_Effects_fadeProfile(custom);
            if (!profile) goto done;
            const size_t offset = (const unsigned char *)profile - batch->custom_payloads;
            if (offset >= batch->custom_payload_size) goto done;
            frame->split_offsets[i] = (unsigned int)offset;
        }
        custom->payload = custom->split_state = 0;
        custom->batch = 0;
        custom->split_filter = 0;
    }
    if (frame->custom_payload_size)
        memcpy(Focal_TestRenderFrame_payloads(frame), batch->custom_payloads, frame->custom_payload_size);
    memcpy(frame->covers, batch->covers, batch->cover_count * sizeof batch->covers[0]);
    memcpy(frame->atlas, batch->atlas, sizeof frame->atlas);
    memcpy(&frame->glyphs, glyphs, sizeof frame->glyphs);
    for (unsigned int page = 0; page < frame->vector_pages; ++page)
        memcpy(frame->vectors + page * page_bytes, vector_pixels(vectors, page), page_bytes);

    const unsigned char clear[] = {FOCAL_TEST_CLEAR, FOCAL_TEST_CLEAR, FOCAL_TEST_CLEAR, 255};
    if (Focal_Software_draw(batch, glyphs, atlases, vector_pixels, pixels, width, height, clear))
        goto done;
    focal_web_parity_result(0, frame, frame_bytes);
    focal_web_parity_result(1, pixels, image_bytes);
    gles_read_pixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (gles_get_current_error() != 0) goto done;
    focal_web_parity_result(2, pixels, image_bytes);
    result = 0;

done:
    free(pixels);
    free(frame);
    return result;
}

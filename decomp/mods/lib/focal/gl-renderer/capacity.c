/* Payload and filter storage; its allocator and lifetime belong to the session. */
#include "focal_layer_gl.h"
#include <string.h>

enum { FILTER_LIMIT = 16 };
static const struct Focal_LayerGLFilter *filters[FILTER_LIMIT];
volatile uint32_t Focal_LayerGL_undimmedDrawers;

int Focal_LayerGL_registerFilter(const struct Focal_LayerGLFilter *filter)
{
    if (!filter || !filter->begin) return -1;
    for (unsigned int i = 0; i < FILTER_LIMIT; ++i) {
        if (filters[i] && filters[i] != filter) continue;
        filters[i] = filter;
        return (int)i + 1;
    }
    return -1;
}

const struct Focal_LayerGLFilter *Focal_LayerGL_filter(uint8_t id)
{
    return id && id <= FILTER_LIMIT ? filters[id - 1u] : 0;
}

int Focal_LayerGL_splitQuad(const struct Focal_LayerGLCustomFrame *frame,
                            const struct Focal_LayerGLVertex vertices[4],
                            Focal_LayerGLQuadSink emit, void *context)
{
    if (!frame->split_filter) return emit(context, vertices);
    return frame->split_filter->split_quad(frame->split_state, vertices, frame->scissor,
                                          vertices[0].paint != vertices[1].paint, emit, context);
}

void *Focal_LayerGL_reserveFrame(struct Focal_LayerGL *r, unsigned int bytes)
{
    const unsigned int offset = (r->custom_payload_size + 7u) & ~7u;
    if (offset < r->custom_payload_size || bytes > UINT32_MAX - offset) return 0;
    if (offset + bytes > r->custom_payload_capacity) {
        if (offset + bytes > r->custom_payload_wanted) r->custom_payload_wanted = offset + bytes;
        return 0;
    }
    r->custom_payload_size = offset + bytes;
    return r->custom_payloads + offset;
}

int Focal_LayerGL_growFrame(struct Focal_LayerGL *r)
{
    if (!r->allocate || !r->release || r->custom_payload_wanted <= r->custom_payload_capacity)
        return -1;
    unsigned int capacity = r->custom_payload_capacity ? r->custom_payload_capacity : 256u;
    while (capacity < r->custom_payload_wanted && capacity <= UINT32_MAX / 2u) capacity *= 2u;
    if (capacity < r->custom_payload_wanted) return -1;
    unsigned char *block = r->allocate(capacity);
    if (!block) return -1;
    if (r->custom_payloads) r->release(r->custom_payloads);
    r->custom_payloads = block;
    r->custom_payload_capacity = capacity;
    return 0;
}

void Focal_LayerGL_initStorage(struct Focal_LayerGL *r)
{
    r->custom_payloads = 0;
    r->custom_payload_size = r->custom_payload_capacity = r->custom_payload_wanted = 0;
    r->allocate = 0;
    r->release = 0;
}

void Focal_LayerGL_setAllocator(struct Focal_LayerGL *r,
                                void *(*allocate)(unsigned int), void (*release)(void *))
{
    /* Never replace the allocator that owns the live block. */
    if (r->custom_payloads) return;
    r->allocate = allocate;
    r->release = release;
}

int Focal_LayerGL_copyPayload(struct Focal_LayerGL *r, struct Focal_LayerGLCustomFrame *frame,
                             const void *payload, uint32_t size)
{
    if (!size) return 0;
    if (!payload) return -1;
    unsigned char *copy = Focal_LayerGL_reserveFrame(r, size);
    if (!copy) return -1;
    memcpy(copy, payload, size);
    frame->payload = copy;
    frame->payload_size = size;
    return 0;
}

void Focal_LayerGL_releaseStorage(struct Focal_LayerGL *r)
{
    r->quads = 0;
    if (r->custom_payloads) r->release(r->custom_payloads);
    r->custom_payloads = 0;
    r->custom_payload_size = r->custom_payload_capacity = r->custom_payload_wanted = 0;
}

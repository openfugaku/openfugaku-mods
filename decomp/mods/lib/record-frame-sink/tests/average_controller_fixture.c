#include <string.h>
#include "x70_record_frame_average.h"

static struct x70_record_frame_average state;
static struct x70_image_plane buffers[4];
static unsigned int pixels[8], inputs[8], count, target, action, finalized_pixel;

int x70_image_planes_match(const struct x70_image_plane *a, const struct x70_image_plane *b)
{
    return a->pitch == b->pitch && a->row_bytes == b->row_bytes && a->rows == b->rows && a->format == b->format;
}

int x70_image_average_begin_weighted_capacity(struct x70_image_average *average,
    const struct x70_image_plane *planes, unsigned int plane_count,
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_weighted_transfer transfer, void *context)
{
    (void)transfer; (void)context;
    memset(average, 0, sizeof(*average));
    memcpy(average->buffers, planes, plane_count * sizeof(*planes));
    average->buffer_count = plane_count;
    average->target = frames;
    average->frames = 1;
    average->latest = *first;
    return 0;
}

int x70_image_average_append(struct x70_image_average *average, const struct x70_image_plane *source)
{
    if (count >= 8) return -28;
    pixels[count++] = inputs[source->address - 100];
    average->latest = *source;
    ++average->frames;
    return 0;
}

int x70_image_average_finalize(struct x70_image_average *average, const struct x70_image_plane *output)
{
    unsigned int i, total = 0;
    if (!average->frames || !count || output->address < 100 || output->address >= 108) return -22;
    for (i = 0; i < count; ++i) total += pixels[i];
    finalized_pixel = total / count;
    inputs[output->address - 100] = finalized_pixel;
    return 0;
}

int x70_record_image_plane(const struct record_image_description *image, struct x70_image_plane *plane)
{
    if (!image || !plane || image->address < 100 || image->address >= 108) return -22;
    *plane = (struct x70_image_plane){image->address, 1, 1, 1, 1, 0};
    return 0;
}

int x70_record_image_transfer(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output, int copy)
{
    (void)stage; (void)b; (void)output;
    if (!copy) return -22;
    pixels[count++] = inputs[a->address - 100];
    return 0;
}

int x70_record_image_weighted_transfer(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output,
    unsigned int a_weight, unsigned int b_weight, int copy)
{
    (void)stage; (void)a; (void)b; (void)output; (void)a_weight; (void)b_weight; (void)copy;
    return 0;
}

int x70_record_frame_sink_begin(struct x70_record_frame_sink *sink)
{
    return sink && sink->consume ? 0 : -22;
}

int x70_record_frame_sink_end(struct x70_record_frame_sink *sink)
{
    return sink && sink->consume ? 0 : -22;
}

static int finish(void *unused, const struct x70_record_frame_event *event)
{
    (void)unused;
    return event->sequence == target ? (int)action : X70_RECORD_FRAME_CONTINUE;
}

int fixture_begin(unsigned int finish_action)
{
    unsigned int i;
    memset(&state, 0, sizeof(state));
    memset(pixels, 0, sizeof(pixels)); memset(inputs, 0, sizeof(inputs));
    count = 0; finalized_pixel = 0; target = 3; action = finish_action;
    for (i = 0; i < 4; ++i) buffers[i] = (struct x70_image_plane){200 + i, 1, 1, 1, 1, 0};
    return x70_record_frame_average_begin(&state, &buffers[0], &buffers[1], 3, 4, finish, 0, 0);
}

int fixture_developed(unsigned int sequence, unsigned int pixel)
{
    struct record_image_description image = {0, 100 + sequence - 1, 0, 1, 1, 1, 0};
    struct x70_record_frame_event event = {0, &image, 0, 0, 0, sequence, X70_RECORD_FRAME_DEVELOPED};
    int result;
    inputs[sequence - 1] = pixel;
    result = state.sink.consume(state.sink.context, &event);
    return result;
}

int fixture_encode(unsigned int sequence)
{
    struct record_image_description image = {0, 100 + sequence - 1, 0, 1, 1, 1, 0};
    struct x70_record_frame_event event = {0, &image, 0, 0, 0, sequence, X70_RECORD_FRAME_ENCODE};
    return state.sink.consume(state.sink.context, &event);
}

int fixture_cancel(void)
{
    return x70_record_frame_average_cancel(&state);
}

int fixture_state(unsigned int selector)
{
    if (selector == 0) return (int)state.received;
    if (selector == 1) return (int)state.accepted;
    if (selector == 2) return (int)state.finalized;
    if (selector == 3) return (int)state.status;
    if (selector == 4) return (int)finalized_pixel;
    if (selector == 5) return (int)state.cancelled;
    return -22;
}

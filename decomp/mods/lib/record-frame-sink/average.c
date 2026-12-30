#include "x70_record_frame_average.h"

static int consume_average(void *context, const struct x70_record_frame_event *event)
{
    struct x70_record_frame_average *state = context;
    struct x70_image_plane source;
    int closing, status;
    if (state->status) return state->status;
    if (event->kind != X70_RECORD_FRAME_DEVELOPED) {
        if (event->sequence != state->sequence) return state->status = -95;
        return (int)state->disposition;
    }
    if (!event->sequence || event->sequence == state->sequence)
        return state->status = -22;
    state->sequence = event->sequence;
    state->disposition = X70_RECORD_FRAME_CONSUMED;
    if (state->finalized) return X70_RECORD_FRAME_CONSUMED;
    if (state->cancelled) {
        ++state->received;
        return X70_RECORD_FRAME_CONSUMED;
    }
    status = x70_record_image_plane(event->image, &source);
    if (status) return state->status = status;
    if (!x70_image_planes_match(&source, &state->reference)) return state->status = -34;
    closing = state->finish(state->context, event);
    if (state->cancelled) {++state->received;return X70_RECORD_FRAME_CONSUMED;}
    if (closing < 0) return state->status = closing;
    if (closing > X70_RECORD_FRAME_SAVE_PREFIX) return state->status = -22;
    state->average.context = event->stage;
    if (closing == X70_RECORD_FRAME_SAVE_PREFIX) {
        if (!state->received) return state->status = -22;
        status = x70_image_average_finalize(&state->average, &source);
        if (status) return state->status = status;
        ++state->received;
        if (state->cancelled) return X70_RECORD_FRAME_CONSUMED;
        state->finalized = 1;
        state->disposition = X70_RECORD_FRAME_SAVE;
        return (int)state->disposition;
    }
    if (!state->received)
        status = x70_record_image_transfer(event->stage, &source, &source, &state->reference, 1);
    else if (state->append)
        status = state->append(event->stage, &state->average, &state->reference, &source);
    else
        status = x70_image_average_append(&state->average, &source);
    if (status == -61) status = 0;
    if (status) return state->status = status;
    ++state->received;
    state->accepted = state->average.frames;
    if (state->cancelled) return X70_RECORD_FRAME_CONSUMED;
    if (closing == X70_RECORD_FRAME_INCLUDE_LAST) {
        status = x70_image_average_finalize(&state->average, &source);
        if (status) return state->status = status;
        if (state->cancelled) return X70_RECORD_FRAME_CONSUMED;
        state->finalized = 1;
        state->disposition = X70_RECORD_FRAME_SAVE;
    }
    return (int)state->disposition;
}

int x70_record_frame_average_begin(struct x70_record_frame_average *state,
    const struct x70_image_plane *reference, const struct x70_image_plane *buffers,
    unsigned int buffer_count, unsigned int capacity, x70_record_frame_finish finish,
    void *context, x70_record_frame_append append)
{
    struct x70_image_plane saved_reference, saved_buffers[X70_AVERAGE_MAX_BUFFERS];
    unsigned int i;
    int status;
    if (!state || !reference || !buffers || !finish || buffer_count > X70_AVERAGE_MAX_BUFFERS)
        return -22;
    if (state->active) return -16;
    saved_reference = *reference;
    for (i = 0; i < buffer_count; ++i) saved_buffers[i] = buffers[i];
    *state = (struct x70_record_frame_average){0};
    status = x70_image_average_begin_weighted_capacity(&state->average, saved_buffers,
        buffer_count, &saved_reference, capacity, x70_record_image_weighted_transfer, 0);
    if (status) return state->status = status;
    state->reference = saved_reference;
    state->finish = finish; state->context = context; state->append = append;
    state->sink.consume = consume_average; state->sink.context = state;
    status = x70_record_frame_sink_begin(&state->sink);
    if (status) return state->status = status;
    state->active = 1;
    return 0;
}

int x70_record_frame_average_end(struct x70_record_frame_average *state)
{
    int status;
    if (!state || !state->active) return -22;
    if (state->average.busy || state->average.borrowed) return -16;
    status = x70_record_frame_sink_end(&state->sink);
    if (status) return status;
    state->active = 0;
    return 0;
}

int x70_record_frame_average_cancel(struct x70_record_frame_average *state)
{
    if (!state || !state->active) return -22;
    if (state->finalized) return -16;
    state->cancelled = 1;
    return 0;
}

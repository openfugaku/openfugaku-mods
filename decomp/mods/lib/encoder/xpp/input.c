#include "fm_hook.h"
#include "../include/fm_jpeg_input.h"

enum { MAX_CAPTURE_ENCODER_CALLBACKS = 8 };

struct encoder_callback {
    FM_StillJpegCallback callback;
    unsigned int priority;
};

static struct encoder_callback callbacks[MAX_CAPTURE_ENCODER_CALLBACKS];
static unsigned int callback_count;

int FM_StillJpeg_registerInput(FM_StillJpegCallback callback, unsigned int priority)
{
    unsigned int i, insertion;
    if (!callback) return 0;
    for (i = 0; i < callback_count; ++i)
        if (callbacks[i].callback == callback) return 1;
    if (callback_count == MAX_CAPTURE_ENCODER_CALLBACKS) return 0;
    for (insertion = 0; insertion < callback_count; ++insertion)
        if (callbacks[insertion].priority > priority) break;
    for (i = callback_count; i > insertion; --i) callbacks[i] = callbacks[i - 1];
    callbacks[insertion].callback = callback;
    callbacks[insertion].priority = priority;
    ++callback_count;
    return 1;
}

int FM_StillJpeg_program(unsigned int *args)
{
    struct FM_StillJpegDescriptor *descriptor =
        (struct FM_StillJpegDescriptor *)args[0];
    struct FM_StillJpegCall call;
    unsigned int i, count;
    if (!descriptor) return 0;
    call.descriptor = descriptor;
    call.input = *descriptor;
    count = callback_count;
    for (i = 0; i < count; ++i)
        if (callbacks[i].callback) callbacks[i].callback(&call);
    return 0;
}

FM_HOOK_ENTRY_ARGS(jpeg_encoder_program, FM_StillJpeg_program);

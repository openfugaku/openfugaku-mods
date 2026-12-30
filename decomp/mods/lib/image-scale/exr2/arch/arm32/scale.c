#include "x70mod.h"
#include "../../../include/fm_image_scale_platform.h"

/* Stock's resize request (current_resize_packet). Strides are in pixels. */
struct resize_request {
    unsigned int mode, shift, scale_x, scale_y;
    unsigned int source, source_stride, source_width, source_height, source_limit_x, source_limit_y;
    unsigned int output, output_stride, margin_x, margin_y;
    unsigned int output_width, output_height, output_last_x, output_last_y;
    const void *distortion;
    void (*completed)(void);
};
_Static_assert(sizeof(struct resize_request) == 0x50, "stock resize request");
int image_warp_initialize(void);
void image_warp_configure(const struct resize_request *request);
void image_warp_start(void);
int image_warp_cancel(void);
int image_warp_release(void);
void dispatch_delay_ticks(int ticks);
extern volatile unsigned int diagnostic_trace_tick_register; /* the kernel tick */
#define TICK_MS 10u

X70_SHARED static volatile unsigned int finished;

static void completed(void)
{
    finished = 1;
}

int FM_ImageScalePlatform_run(const struct FM_ImageScaleJob *job, unsigned int inset_x, unsigned int inset_y,
                              unsigned int milliseconds)
{
    unsigned int width = job->width - 2u * inset_x, height = job->height - 2u * inset_y, start;
    const struct resize_request request = {.scale_x = job->scale, .scale_y = job->scale,
        .source = (unsigned int)job->source, .source_stride = job->pitch / 2u, .source_width = job->width,
        .source_height = job->height, .output = (unsigned int)job->output + inset_y * job->pitch + inset_x * 2u,
        .output_stride = job->pitch / 2u, .output_width = width, .output_height = height, .output_last_x = width - 1u,
        .output_last_y = height - 1u, .completed = completed};

    if (job->width % 32u || job->height % 16u)
        return 0;
    image_warp_initialize(); /* stock's lock: waits while anyone else scales */
    finished = 0;
    image_warp_configure(&request);
    image_warp_start();
    start = diagnostic_trace_tick_register;
    while (!finished && (diagnostic_trace_tick_register - start) * TICK_MS <= milliseconds)
        dispatch_delay_ticks(1);
    image_warp_cancel(); /* also ends a finished job */
    image_warp_release();
    return (int)finished;
}

/* Stock's merge engine as the averaging tree's transfer, called as stock's
 * multiple exposure calls it: init, setup, submit, wait, cleanup, deinit. */
#include "x70mod.h"
#include "burst.h"
#include <string.h>

extern int merge_driver_init(void);
extern int merge_driver_deinit(void);
extern int merge_setup_dispatch(void *header);
extern int merge_submit(void *frames, unsigned int lock);
extern void merge_status_getter(unsigned int status[4]);
extern int merge_cleanup(void);

extern int dispatch_delay_request(int ticks);
extern unsigned int dispatch_elapsed_milliseconds(unsigned int since);

/* A full plane takes far longer than a task switch: sleep between looks. */
enum { SPINS = 200, LIMIT_MS = 3000 };

struct merge_header {
    unsigned int mode, reserved[22], inputs, weight[2], rest[2];
};
struct merge_frames {
    unsigned int input[2], reserved0[3], input_stride[2], reserved1[3];
    unsigned int width, rows, output, output_stride, rest[14];
};
_Static_assert(__builtin_offsetof(struct merge_header, inputs) == 0x5c, "merge header");
_Static_assert(__builtin_offsetof(struct merge_frames, input_stride) == 0x14, "merge inputs");
_Static_assert(__builtin_offsetof(struct merge_frames, width) == 0x28, "merge size");
_Static_assert(__builtin_offsetof(struct merge_frames, output) == 0x30, "merge output");

int FM_BurstAverage_transfer(void *context, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output,
    unsigned int a_weight, unsigned int b_weight, int copy)
{
    static struct merge_header header;
    static struct merge_frames frames;
    unsigned int status[4], polls = 0, start = dispatch_elapsed_milliseconds(0);
    int error = 0;
    (void)context;
    memset(&header, 0, sizeof header);
    memset(&frames, 0, sizeof frames);
    header.mode = 3;
    header.inputs = 2;
    header.weight[0] = copy ? 256 : a_weight;
    header.weight[1] = copy ? 0 : b_weight;
    frames.input[0] = a->address;
    frames.input[1] = copy ? a->address : b->address;
    frames.input_stride[0] = a->pitch / 2;
    frames.input_stride[1] = (copy ? a->pitch : b->pitch) / 2;
    frames.width = output->row_bytes / 2;
    frames.rows = output->rows;
    frames.output = output->address;
    frames.output_stride = output->pitch / 2;
    if (merge_driver_init()) return -5;
    if (merge_setup_dispatch(&header) || merge_submit(&frames, 1)) {
        error = -5;
    } else {
        for (;;) {
            merge_status_getter(status);
            if ((status[0] & 1) && (status[2] & 1)) break;
            if (++polls <= SPINS) continue;
            if (dispatch_elapsed_milliseconds(0) - start > LIMIT_MS) { error = -110; break; }
            (void)dispatch_delay_request(1);
        }
        /* Stock's cleanup waits for the same status without a bound, so not after a timeout. */
        if (!error && merge_cleanup()) error = -5;
    }
    (void)merge_driver_deinit();
    return error;
}

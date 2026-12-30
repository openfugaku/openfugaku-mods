#include "x70mod.h"
#include "../../../include/fm_image_combination_platform.h"

/* Stock mode-7 request (record_current_process_geometry; ABI from
 * fff480-timing-probe): a source is named by the address of the middle byte
 * of its middle row. */
struct geometry_request {
    unsigned int mode, centers[4], addresses[5], strides[5], lines[5], width;
    unsigned int output, output_stride, output_width, output_lines, reserved, input_count;
    void (*completed)(void);
    unsigned int values[6];
};
_Static_assert(sizeof(struct geometry_request) == 0x88, "stock mode-7 request");
int image_geometry_initialize(void);
int image_geometry_release(void);
int image_geometry_wait(void);
int image_geometry_publish_request(const struct geometry_request *);
void image_geometry_begin(void);
extern volatile unsigned int diagnostic_trace_tick_register; /* the kernel tick */
#define TICK_MS 10u

#define GEOMETRY_SUM 7u
#define GEOMETRY_BLEND 5u /* a mask at a quarter of the size */

/* The engine reads the request and coefficients after begin: both stay put
 * until completion. */
X70_SHARED static struct geometry_request request;
X70_SHARED static int coefficients[FM_IMAGE_COMBINATION_SOURCES];
X70_SHARED static volatile unsigned int owned, finished;

static void completed(void)
{
    __asm__ volatile("dsb" ::: "memory");
    finished = 1;
}

/* Stock's lock first (it blocks while any job runs): the request is the engine's until completion. */
static void prepare(unsigned int mode, unsigned int row_bytes, unsigned int rows, void *output,
                    unsigned int output_pitch)
{
    unsigned int i;
    image_geometry_initialize();
    for (i = 0; i < sizeof(request) / 4u; ++i)
        ((unsigned int *)&request)[i] = 0;
    request.mode = mode;
    request.width = row_bytes;
    request.output = (unsigned int)output;
    request.output_stride = output_pitch;
    request.output_width = row_bytes;
    request.output_lines = rows;
    request.completed = completed;
}

/* Stock finds a raster's origin again from its middle. A mask has one byte for `scale` x `scale` pixels of two bytes. */
static void set_input(unsigned int index, const void *pixels, unsigned int pitch, unsigned int scale)
{
    request.centers[index] = (unsigned int)pixels + request.width / 2u / (scale == 1u ? 1u : 2u * scale) +
                             pitch * (request.output_lines / 2u / scale);
    request.strides[index] = pitch;
    request.lines[index] = request.output_lines;
}

static int launch(void)
{
    finished = 0;
    if (image_geometry_publish_request(&request)) {
        image_geometry_release();
        return FM_IMAGE_COMBINATION_REFUSED;
    }
    owned = 1;
    __asm__ volatile("dsb" ::: "memory");
    image_geometry_begin();
    return FM_IMAGE_COMBINATION_OK;
}

int FM_ImageCombinationPlatform_start(const struct FM_ImageCombination *job)
{
    unsigned int i;
    if (owned)
        return FM_IMAGE_COMBINATION_BUSY;
    prepare(GEOMETRY_SUM, job->row_bytes, job->rows, job->output, job->output_pitch);
    for (i = 0; i < FM_IMAGE_COMBINATION_SOURCES; ++i)
        coefficients[i] = i < job->count ? job->sources[i].weight : 0;
    for (i = 0; i < job->count; ++i)
        set_input(i, job->sources[i].pixels, job->sources[i].pitch, 1u);
    request.input_count = job->count;
    request.values[2] = (unsigned int)coefficients;
    return launch();
}

int FM_ImageCombinationPlatform_startBlend(const struct FM_ImageCombinationBlend *job)
{
    if (job->rows % 16u)
        return FM_IMAGE_COMBINATION_INVALID;
    if (owned)
        return FM_IMAGE_COMBINATION_BUSY;
    prepare(GEOMETRY_BLEND, job->row_bytes, job->rows, job->base, job->pitch);
    set_input(0, job->base, job->pitch, 1u);
    set_input(1, job->picture, job->pitch, 1u);
    set_input(3, job->mask, job->mask_pitch, FM_IMAGE_COMBINATION_MASK_SCALE);
    request.input_count = 2;
    return launch();
}

int FM_ImageCombinationPlatform_poll(void)
{
    if (!owned)
        return FM_IMAGE_COMBINATION_IDLE;
    if (!finished)
        return FM_IMAGE_COMBINATION_RUNNING;
    /* Completed: stock's own wait and release, as record_current_process_geometry ends. */
    image_geometry_wait();
    image_geometry_release();
    owned = 0;
    return FM_IMAGE_COMBINATION_OK;
}

int FM_ImageCombinationPlatform_wait(unsigned int milliseconds)
{
    unsigned int start = diagnostic_trace_tick_register;
    int status;
    while ((status = FM_ImageCombinationPlatform_poll()) == FM_IMAGE_COMBINATION_RUNNING)
        if ((diagnostic_trace_tick_register - start) * TICK_MS > milliseconds)
            return FM_IMAGE_COMBINATION_TIMED_OUT;
    return status;
}

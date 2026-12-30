#include "../include/fm_jpeg_strips.h"
#include <string.h>  /* memset for zero-initialized stock request fields */
#include "fm_tasks.h"
#include "x70_timer_clock.h"

/* X-T30 II 2.04: follow the IMS task's decode/scale and 02228bec's direct
 * encoder sequence. Never enter the size-preset selector or use IMS DRAM.
 * The stock drivers serialize with their own clients. Always detach before
 * returning the caller's buffers or accepting the next operation. */
extern void image_decode_start(uint32_t *request);
extern void image_decode_release(void);
extern int image_scale_acquire(void);
extern int image_scale_start(uint32_t *request);
extern int image_scale_stop(void);
extern int image_scale_release(void);
extern void image_encode_acquire(void);
extern void image_encode_configure(uint32_t *request);
extern void image_encode_start(uint32_t *request, unsigned flush);
extern void image_encode_stop(void);
extern void image_encode_release(void);

#define ADDRESS(p) ((uint32_t)(uintptr_t)(p))
enum { IMAGE_TIMEOUT_MS = 1000 };
static FM_TaskId waiter;
static unsigned completed;

int FM_JpegStrips_begin(void)
{
    struct FM_TaskRunning running;
    if (!FM_Tasks_current(&running) || !running.task) return 0;
    waiter = running.task;
    return 1;
}

/* Auto-created workers have a wake count, not a matching event flag.
 * A wake is only a hint; the callback publishes the descriptor writes. */
static void image_done(void)
{
    __atomic_store_n(&completed, 1, __ATOMIC_RELEASE);
    FM_Tasks_wake(waiter);
}

static uint32_t start_job(void)
{
    __atomic_store_n(&completed, 0, __ATOMIC_RELEASE);
    return FM_TimerClock_milliseconds();
}

static int wait_image(struct FM_JpegStripsEngine *engine)
{
    uint32_t start = FM_TimerClock_milliseconds(), remaining = IMAGE_TIMEOUT_MS;
    do {
        /* Consume the notification even when the callback ran inline. */
        ++engine->waits;
        engine->wait_rc = FM_Tasks_waitWake(remaining);
        if (engine->wait_rc) return 0;
        if (__atomic_load_n(&completed, __ATOMIC_ACQUIRE)) return 1;
        uint32_t elapsed = FM_TimerClock_milliseconds() - start;
        if (elapsed >= IMAGE_TIMEOUT_MS) break;
        remaining = IMAGE_TIMEOUT_MS - elapsed;
    } while (remaining);
    engine->wait_rc = -50;
    return 0;
}

static void finish_job(struct FM_JpegStripsEngine *engine, uint32_t start)
{
    engine->callback = __atomic_load_n(&completed, __ATOMIC_ACQUIRE);
    engine->ms += FM_TimerClock_milliseconds() - start;
    ++engine->jobs;
}

int FM_JpegStrips_decode(struct FM_JpegStripsEngine *engine, struct FM_JpegStripsDimensions *out,
                         unsigned width, unsigned height, const uint8_t *jpeg, unsigned bytes,
                         uint8_t *plane)
{
    uint32_t dec[19] = { [1] = width, [2] = height, [5] = ADDRESS(jpeg),
        [6] = bytes, [7] = ADDRESS(plane), [12] = 1, [17] = ADDRESS(image_done) };
    uint32_t start = start_job();
    image_decode_start(dec);
    int ok = wait_image(engine);
    image_decode_release();
    finish_job(engine, start);
    engine->status = dec[9] & 255;
    engine->bytes = dec[8];
    out->width = dec[3];
    out->height = dec[4];
    return ok;
}

int FM_JpegStrips_resize(struct FM_JpegStripsEngine *engine, struct FM_JpegStripsScaler *result,
                         const uint8_t *plane, unsigned width, unsigned height,
                         uint8_t *output, unsigned output_width)
{
    uint32_t scale[12] = { ADDRESS(plane), ADDRESS(output), width, height,
        output_width, height, width, output_width, ADDRESS(image_done) };
    uint32_t start = start_job();
    result->acquire = image_scale_acquire();
    if (result->acquire) return 0;
    result->start = image_scale_start(scale);
    int ok = !result->start && wait_image(engine);
    result->stop = image_scale_stop();
    result->release = image_scale_release();
    finish_job(engine, start);
    return ok && !result->stop && !result->release;
}

int FM_JpegStrips_encode(struct FM_JpegStripsEngine *engine, const uint8_t *plane,
                         unsigned width, unsigned height, const uint8_t quant[2][64],
                         uint8_t *jpeg, unsigned capacity)
{
    uint32_t enc[19] = { [0] = width, [3] = width, [4] = height,
        [6] = ADDRESS(plane), [8] = ADDRESS(jpeg), [10] = capacity, [11] = capacity,
        [13] = 0x100, [14] = ADDRESS(quant[0]), [15] = ADDRESS(quant[1]),
        [17] = 1, [18] = ADDRESS(image_done) };
    uint32_t start = start_job();
    image_encode_acquire();
    image_encode_configure(enc);
    image_encode_start(enc, 1);
    int ok = wait_image(engine);
    image_encode_stop();
    image_encode_release();
    finish_job(engine, start);
    engine->status = enc[13] & 255;
    engine->bytes = enc[12];
    return ok;
}

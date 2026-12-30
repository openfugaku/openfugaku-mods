#include "../include/xpp_audio_capture.h"
#include "owned.h"

#include <string.h>

#include "gen/audio_capture_xpp_target.generated.h"
#include "fm_caches.h"
#include "x70_lifetime.h"

#ifndef XPP_AUDIO_CAPTURE_COPY
#define XPP_AUDIO_CAPTURE_COPY memcpy
#else
void *XPP_AUDIO_CAPTURE_COPY(void *destination, const void *source, size_t bytes);
#endif

extern unsigned dispatch_current_task(void);
extern volatile unsigned char input_record_mode, movie_drive, ui_mode, ui_mode_pending;
extern volatile unsigned char ui_mode_previous;
extern volatile unsigned char wave_capture_state, wave_input_driver_state;
extern volatile uint32_t wave_input_segment_head, wave_input_segments[], kernel_tick_count;
extern volatile uint32_t wave_capture_complete, wave_capture_queued;
extern volatile uint32_t wave_capture_descriptors[];

#define PCM_FRAMES AUDIO_CAPTURE_XPP_AUDIO_PCM_FRAMES
#define PCM_BYTES (PCM_FRAMES * 2u * sizeof(int16_t))
#define RING_DEPTH AUDIO_CAPTURE_XPP_AUDIO_RING_DEPTH
#define DESCRIPTOR_WORDS AUDIO_CAPTURE_XPP_AUDIO_DESCRIPTOR_WORDS
#define POOL_BASE AUDIO_CAPTURE_XPP_AUDIO_MOVIE_POOL_BASE
#define POOL_STRIDE AUDIO_CAPTURE_XPP_AUDIO_MOVIE_POOL_STRIDE
#define POOL_COUNT AUDIO_CAPTURE_XPP_AUDIO_MOVIE_POOL_COUNT
#define MAX_BACKLOG 2u
#define FRAME_BYTES (2u * sizeof(int16_t))
#define SEGMENT_COUNT 512u
#define SEGMENT_WORDS 4u
#define SEGMENT_FRAMES 240u
#define SEGMENT_BYTES (SEGMENT_FRAMES * FRAME_BYTES)
#define FRAMES_PER_TICK (PCM_FRAMES / 100u)
#define SAFETY_TICKS 3u  /* 20 ms margin and one 10 ms clock quantization interval. */

static int16_t *staging;
static unsigned cursor, offset, timed_cursor, block_start_tick;
static int owned_session;

static unsigned distance(unsigned newer, unsigned older)
{
    return (newer - older) & (RING_DEPTH - 1u);
}

static int rec_mode(void)
{
    const unsigned mode = ui_mode;
    return (mode == AUDIO_CAPTURE_XPP_AUDIO_UI_REC ||
            (mode == AUDIO_CAPTURE_XPP_AUDIO_UI_SETUP_REC &&
             ui_mode_previous == AUDIO_CAPTURE_XPP_AUDIO_UI_REC)) && !ui_mode_pending;
}

static int movie_mode(void)
{
    return rec_mode() &&
           input_record_mode == AUDIO_CAPTURE_XPP_AUDIO_MOVIE_DRIVE &&
           movie_drive == AUDIO_CAPTURE_XPP_AUDIO_MOVIE_DRIVE &&
           wave_capture_state == AUDIO_CAPTURE_XPP_AUDIO_WAVE_ACTIVE;
}

static int stills_mode(void)
{
    return rec_mode() && input_record_mode && movie_drive &&
           input_record_mode != AUDIO_CAPTURE_XPP_AUDIO_MOVIE_DRIVE &&
           movie_drive != AUDIO_CAPTURE_XPP_AUDIO_MOVIE_DRIVE;
}

static int read_window(unsigned *complete, unsigned *queued)
{
    *complete = wave_capture_complete;
    *queued = wave_capture_queued;
    return *complete < RING_DEPTH && *queued < RING_DEPTH &&
           distance(*queued, *complete) <= POOL_COUNT;
}

static int pool_block(uintptr_t pointer)
{
    for (unsigned i = 0; i < POOL_COUNT; ++i)
        if (pointer == POOL_BASE + i * POOL_STRIDE)
            return 1;
    return 0;
}

int xpp_audio_capture_start(void)
{
    unsigned complete = 0, queued;
    if (dispatch_current_task() != AUDIO_CAPTURE_XPP_AUDIO_UI_TASK)
        return -1;
    if (staging)
        return (owned_session ? stills_mode() && FM_capture_owned_active() : movie_mode()) ? 0 : -1;
    const int stills = stills_mode();
    if (!stills && (!movie_mode() || !read_window(&complete, &queued) ||
                    complete == queued))
        return -1;
    staging = x70_malloc(stills ? FM_CAPTURE_BUFFER_COUNT * FM_CAPTURE_CHUNK_FRAMES *
                                  2u * sizeof(int16_t) : PCM_BYTES);
    if (!staging)
        return -1;
    owned_session = stills;
    if (stills) {
        if (FM_capture_owned_start()) {
            xpp_audio_capture_stop();
            return -1;
        }
    } else {
        cursor = complete;
        offset = 0;
        timed_cursor = RING_DEPTH;
    }
    return 0;
}

static unsigned movie_prefix(unsigned candidate, uintptr_t block)
{
    /* The receive ISR advances head only when DMA finishes a 240-frame
     * segment in the running state. Match both sides of that boundary
     * to the active WAVE descriptor before considering PCM readable. */
    const unsigned head = wave_input_segment_head;
    if (wave_input_driver_state != 1 || head >= SEGMENT_COUNT)
        return 0;
    const unsigned previous = (head - 1u) & (SEGMENT_COUNT - 1u);
    const volatile uint32_t *done = &wave_input_segments[previous * SEGMENT_WORDS];
    const volatile uint32_t *running = &wave_input_segments[head * SEGMENT_WORDS];
    const uintptr_t next = running[0];
    if (next <= block || next >= block + PCM_BYTES ||
        (next - block) % SEGMENT_BYTES ||
        done[0] != next - SEGMENT_BYTES ||
        done[1] != SEGMENT_FRAMES || running[1] != SEGMENT_FRAMES ||
        wave_input_segment_head != head || wave_input_driver_state != 1)
        return 0;

    const unsigned written = (next - block) / FRAME_BYTES;
    const unsigned now = kernel_tick_count;
    if (timed_cursor != candidate) {
        /* Estimate the start of this block from the observed segment cursor.
         * This also establishes a clock anchor in the first block. */
        block_start_tick = now - written / FRAMES_PER_TICK;
        timed_cursor = candidate;
    }
    const unsigned age = now - block_start_tick;
    if (age <= SAFETY_TICKS || age > PCM_FRAMES / FRAMES_PER_TICK + SAFETY_TICKS)
        return 0;
    const unsigned estimate = (age - SAFETY_TICKS) * FRAMES_PER_TICK;
    return estimate < written ? estimate : written;
}

static unsigned copy_movie(unsigned complete, unsigned queued, unsigned copied)
{
    const unsigned candidate = cursor;
    const int partial = candidate == complete;
    if (partial && candidate == queued)
        return 0;
    const volatile uint32_t *descriptor = &wave_capture_descriptors[candidate * DESCRIPTOR_WORDS];
    const uintptr_t pointer = descriptor[0];
    if (descriptor[1] != PCM_FRAMES || !pool_block(pointer))
        return 0;

    /* Later descriptors may be armed for DMA, including reuse of a block
     * that has already completed. That address is unsafe to copy. */
    for (unsigned i = distance(candidate + 1u, 0u); i != queued; i = distance(i + 1u, 0u))
        if (wave_capture_descriptors[i * DESCRIPTOR_WORDS] == pointer)
            return 0;

    const unsigned end = partial ? movie_prefix(candidate, pointer) : PCM_FRAMES;
    if (end <= offset)
        return 0;
    unsigned count = end - offset;
    if (count > PCM_FRAMES - copied)
        count = PCM_FRAMES - copied;
    const void *pcm = (const void *)(pointer + offset * FRAME_BYTES);
    const unsigned bytes = count * FRAME_BYTES;
    /* Part of a stock DMA block. */
    FM_Caches_transferEnclosing(pcm, bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    XPP_AUDIO_CAPTURE_COPY(staging + 2u * copied, pcm, bytes);

    /* A producer may preempt the UI task during cache maintenance or copy.
     * Discard a copy if the observed ownership window changed. */
    if (!movie_mode() || wave_capture_complete != complete ||
        wave_capture_queued != queued || descriptor[0] != pointer ||
        descriptor[1] != PCM_FRAMES || (partial && wave_input_driver_state != 1))
        return 0;
    return count;
}

static unsigned movie_next(unsigned complete, unsigned queued)
{
    const unsigned backlog = distance(complete, cursor);
    if (backlog > MAX_BACKLOG) {
        /* Drop older history when the caller falls behind the live stream. */
        cursor = distance(complete, 1u);
        offset = 0;
        timed_cursor = RING_DEPTH;
    }

    unsigned copied = copy_movie(complete, queued, 0);
    if (cursor != complete) {
        /* Deliver the unreturned tail, then append the current prefix if it
         * fits. Even a rejected completed descriptor is no longer live. */
        cursor = distance(cursor + 1u, 0u);
        offset = 0;
        if (copied && copied < PCM_FRAMES && cursor == complete)
            offset = copy_movie(complete, queued, copied);
        return copied + offset;
    }
    offset += copied;
    return copied;
}

int xpp_audio_capture_next(const int16_t **stereo, unsigned *frames)
{
    *stereo = NULL;
    *frames = 0;
    if (dispatch_current_task() != AUDIO_CAPTURE_XPP_AUDIO_UI_TASK || !staging)
        return 0;

    if (owned_session) {
        if (!stills_mode()) {
            xpp_audio_capture_stop();
            return 0;
        }
        *frames = FM_capture_owned_next(staging);
    } else {
        unsigned complete, queued;
        if (!movie_mode() || !read_window(&complete, &queued)) {
            xpp_audio_capture_stop();
            return 0;
        }
        *frames = movie_next(complete, queued);
    }

    if (!*frames)
        return 0;
    *stereo = staging;
    return 1;
}

void xpp_audio_capture_stop(void)
{
    if (dispatch_current_task() != AUDIO_CAPTURE_XPP_AUDIO_UI_TASK)
        return;
    if (owned_session && FM_capture_owned_stop())
        return;
    owned_session = 0;
    if (staging) {
        x70_free(staging);
        staging = NULL;
    }
}

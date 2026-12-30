#include "xpp_audio_capture.h"
#include "fm_caches.h"

#include <assert.h>
#include <stddef.h>

#include "gen/audio_capture_xpp_target.generated.h"

#define FRAMES AUDIO_CAPTURE_XPP_AUDIO_PCM_FRAMES
#define DEPTH AUDIO_CAPTURE_XPP_AUDIO_RING_DEPTH
#define WORDS AUDIO_CAPTURE_XPP_AUDIO_DESCRIPTOR_WORDS
#define BASE AUDIO_CAPTURE_XPP_AUDIO_MOVIE_POOL_BASE
#define STRIDE AUDIO_CAPTURE_XPP_AUDIO_MOVIE_POOL_STRIDE

volatile unsigned char input_record_mode, movie_drive, ui_mode, ui_mode_pending;
volatile unsigned char ui_mode_previous;
volatile unsigned char wave_capture_state, wave_input_driver_state;
volatile uint32_t wave_input_segment_head, wave_input_segments[512 * 4], kernel_tick_count;
volatile uint32_t wave_capture_complete, wave_capture_queued;
volatile uint32_t wave_capture_descriptors[DEPTH * WORDS];

static int16_t block[FRAMES * 2u];
static int16_t fake_pcm[AUDIO_CAPTURE_XPP_AUDIO_MOVIE_POOL_COUNT];
static unsigned task = AUDIO_CAPTURE_XPP_AUDIO_UI_TASK;
static unsigned invalidations, copies, releases;
static int allocated, fail_allocation, advance_during_copy;
static const void *invalidated;
static unsigned invalidated_size;

int FM_capture_owned_active(void) { return 0; }
int FM_capture_owned_start(void) { return -1; }
unsigned FM_capture_owned_next(int16_t *staging) { (void)staging; return 0; }
int FM_capture_owned_stop(void) { return 0; }

unsigned dispatch_current_task(void) { return task; }

void *x70_malloc(unsigned size)
{
    assert(size == sizeof(block) && !allocated);
    if (fail_allocation)
        return NULL;
    allocated = 1;
    return block;
}

void x70_free(void *pointer)
{
    assert(pointer == block && allocated);
    allocated = 0;
    ++releases;
}

int FM_Caches_transferEnclosing(const void *source, unsigned size, enum FM_CachesKind kind,
                                enum FM_CachesFlags flags)
{
    (void)flags;
    assert(kind == FM_CACHES_INVALIDATE);
    assert(size && size <= sizeof(block) && invalidated == NULL);
    invalidated_size = size;
    invalidated = source;
    ++invalidations;
    return 1;
}

void *test_copy(void *destination, const void *source, size_t size)
{
    const uintptr_t address = (uintptr_t)source;
    assert(destination >= (void *)block && (char *)destination + size <= (char *)(block + FRAMES * 2u));
    assert(size == invalidated_size && source == invalidated);
    assert(address >= BASE && (address - BASE) % STRIDE + size <= sizeof(block));
    const unsigned index = (address - BASE) / STRIDE;
    assert(index < sizeof(fake_pcm) / sizeof(fake_pcm[0]));
    *(int16_t *)destination = fake_pcm[index];
    invalidated = NULL;
    ++copies;
    if (advance_during_copy)
        ++wave_capture_queued;
    return destination;
}

static void descriptor(unsigned slot, unsigned buffer)
{
    wave_capture_descriptors[slot * WORDS] = BASE + buffer * STRIDE;
    wave_capture_descriptors[slot * WORDS + 1] = FRAMES;
}

static void next_frames(unsigned expected, int16_t first)
{
    unsigned frames = 7;
    const int16_t *samples = block;
    assert(xpp_audio_capture_next(&samples, &frames) == (expected != 0));
    if (expected)
        assert(samples == block && frames == expected && samples[0] == first);
    else
        assert(samples == NULL && frames == 0);
}

static void segment(unsigned slot, uintptr_t address)
{
    wave_input_segments[slot * 4] = address;
    wave_input_segments[slot * 4 + 1] = 240;
}

static void test_partial(void)
{
    wave_capture_complete = 10;
    wave_capture_queued = 12;
    descriptor(10, 0);
    descriptor(11, 1);
    wave_input_driver_state = 1;
    wave_input_segment_head = 0;
    segment(511, BASE + 5 * 960);
    segment(0, BASE + 6 * 960);
    kernel_tick_count = UINT32_MAX;
    assert(xpp_audio_capture_start() == 0);

    /* Initial clock estimate with a 30 ms guard yields no safe prefix. */
    next_frames(0, 0);
    kernel_tick_count += 5;
    next_frames(1440, -70);
    /* A clock advancing with DMA parked cannot expose the next segment. */
    kernel_tick_count += 5;
    next_frames(0, 0);

    /* The next pointer alone is insufficient if the previous segment or
     * its length fails to identify the same active block. */
    wave_input_segment_head = 2;
    segment(2, BASE + 8 * 960);
    next_frames(0, 0);
    segment(1, BASE + 7 * 960);
    next_frames(480, -70);

    /* Finish the current block and leave the next one to the fallback. */
    wave_capture_complete = 11;
    next_frames(FRAMES - 1920, -70);
    next_frames(0, 0);
    wave_capture_complete = wave_capture_queued = 12;
    next_frames(FRAMES, 123);
    xpp_audio_capture_stop();
}

int main(void)
{
    assert(xpp_audio_capture_start() < 0);
    ui_mode = AUDIO_CAPTURE_XPP_AUDIO_UI_REC;
    assert(xpp_audio_capture_start() < 0);

    input_record_mode = movie_drive = AUDIO_CAPTURE_XPP_AUDIO_MOVIE_DRIVE;
    wave_capture_state = AUDIO_CAPTURE_XPP_AUDIO_WAVE_ACTIVE;
    assert(xpp_audio_capture_start() < 0);
    wave_capture_complete = DEPTH - 1;
    wave_capture_queued = 1;
    descriptor(DEPTH - 1, 0);
    descriptor(0, 1);
    fake_pcm[0] = -70;
    fake_pcm[1] = 123;
    task = 0;
    assert(xpp_audio_capture_start() < 0);
    task = AUDIO_CAPTURE_XPP_AUDIO_UI_TASK;
    fail_allocation = 1;
    assert(xpp_audio_capture_start() < 0);
    fail_allocation = 0;
    assert(xpp_audio_capture_start() == 0);
    next_frames(0, 0);
    assert(invalidations == 0);
    wave_capture_complete = 0;
    assert(xpp_audio_capture_start() == 0);
    next_frames(FRAMES, -70);
    next_frames(0, 0);

    ui_mode_previous = AUDIO_CAPTURE_XPP_AUDIO_UI_REC;
    ui_mode = AUDIO_CAPTURE_XPP_AUDIO_UI_SETUP_REC;
    wave_capture_complete = 1;
    next_frames(FRAMES, 123);
    assert(copies == 2 && invalidations == 2);

    /* A completed descriptor already queued for reuse cannot be read. */
    descriptor(1, 2);
    descriptor(2, 2);
    wave_capture_complete = 2;
    wave_capture_queued = 3;
    next_frames(0, 0);
    assert(copies == 2);

    descriptor(2, 4);
    wave_capture_descriptors[2 * WORDS + 1] = FRAMES - 1;
    wave_capture_complete = 3;
    next_frames(0, 0);
    descriptor(3, AUDIO_CAPTURE_XPP_AUDIO_MOVIE_POOL_COUNT);
    wave_capture_complete = wave_capture_queued = 4;
    next_frames(0, 0);
    assert(copies == 2);

    descriptor(4, 3);
    wave_capture_complete = wave_capture_queued = 5;
    advance_during_copy = 1;
    next_frames(0, 0);
    advance_during_copy = 0;

    /* After a long pause, use the most recent complete descriptor. */
    descriptor(8, 3);
    fake_pcm[3] = 19;
    wave_capture_complete = 9;
    wave_capture_queued = 10;
    next_frames(FRAMES, 19);
    assert(copies == 4 && invalidations == 4);

    ui_mode_pending = 4;
    next_frames(0, 0);
    assert(releases == 1 && !allocated);
    xpp_audio_capture_stop();
    assert(releases == 1);
    ui_mode_pending = 0;
    assert(xpp_audio_capture_start() == 0);
    wave_capture_queued = DEPTH;
    next_frames(0, 0);
    assert(releases == 2 && !allocated);
    assert(xpp_audio_capture_start() < 0);
    test_partial();
}

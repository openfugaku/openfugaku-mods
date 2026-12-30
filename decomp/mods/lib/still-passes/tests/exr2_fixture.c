#define _POSIX_C_SOURCE 200112L
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "fm_still_fixture.h"
#include "../exr2/picture.h"

enum { ROW = FM_STILL_TEST_ROW_BYTES, HEIGHT = FM_STILL_TEST_HEIGHT, STRIDE = ROW + 8 };

static uint8_t raster[HEIGHT * STRIDE];
static FM_StillExr2Picture picture;
static FM_StillChain chain;
static FM_StillEntry entries[16];
static FM_StillTestOptions options;
static atomic_size_t opened_views, native_views, writes;
static size_t live_leases, stopped_leases;

static uint8_t *original;
static bool native_view;

static void *acquire(void *context, size_t bytes, size_t alignment)
{
    (void)context;
    if (options.scratch_ceiling && bytes > options.scratch_ceiling)
        return NULL;
    if (alignment < sizeof(void *))
        alignment = sizeof(void *);
    void *storage;
    if (posix_memalign(&storage, alignment, bytes))
        return NULL;
    ++live_leases;
    return storage;
}

static void release(void *context, void *storage, FM_StillOutcome outcome)
{
    (void)context;
    --live_leases;
    stopped_leases += outcome == FM_STILL_STOPPED;
    free(storage);
}

static void *reserve(void *self, const FM_StillScratchSpec *spec, const size_t *sizes,
                     size_t count, size_t bands)
{
    uint8_t *extra;
    return FM_StillExr2ReserveScratch(self, spec, sizes, count, bands, 0, &extra);
}

static void *allocate_state(void *context, size_t bytes, size_t alignment)
{
    return FM_StillExr2State(context, bytes, alignment);
}

static void release_state(void *context, void *state)
{
    (void)context;
    (void)state;
}

static void *slot(void *self, void *lease, size_t index, size_t band)
{
    const FM_StillExr2Picture *picture = self;
    const FM_StillScratchSlot *slot = &picture->slots[index];
    return (uint8_t *)lease + slot->offset + slot->bytes * band;
}

static void release_scratch(void *context, void *storage, FM_StillOutcome outcome)
{
    FM_StillExr2Picture *picture = context;
    release(picture->context, storage, outcome);
}

static uint32_t band_rows(void *self, const FM_StillDescription *description)
{
    (void)self;
    (void)description;
    return options.band_rows;
}

static uint32_t next_frontier(void *self, uint32_t previous, uint32_t height)
{
    (void)self;
    return height - previous < options.band_rows ? height : previous + options.band_rows;
}

static bool begin(void *self, FM_StillAccess access, bool native)
{
    const FM_StillExr2Picture *current = self;
    native_view = native;
    if (access != FM_STILL_READ_ORIGINAL)
        return true;
    size_t row_bytes = 2u * current->width;
    original = malloc(row_bytes * current->height);
    if (!original)
        return false;
    for (uint32_t row = 0; row < current->height; ++row)
        memcpy(original + row * row_bytes, current->pixels + row * current->stride, row_bytes);
    return true;
}

static bool end(void *self, bool completed)
{
    (void)self;
    free(original);
    original = NULL;
    return completed;
}

typedef struct {
    FM_StillWorkFn work;
    void *context;
    size_t count, first, step;
    bool complete;
} Worker;

static void *worker(void *opaque)
{
    Worker *job = opaque;
    job->complete = false;
    for (size_t i = job->first; i < job->count; i += job->step) {
        size_t band = options.reverse_bands ? job->count - i - 1 : i;
        if (!job->work(job->context, band))
            return NULL;
    }
    job->complete = true;
    return NULL;
}

static bool walk(void *context, size_t bands, FM_StillWorkFn work, void *state)
{
    (void)context;
    bool split = bands > 1 && options.workers > 1;
    Worker caller = {work, state, bands, 0, split ? 2u : 1u, false};
    Worker other = {work, state, bands, 1, 2, false};
    pthread_t thread;
    if (split && pthread_create(&thread, NULL, worker, &other))
        return false;
    worker(&caller);
    if (split)
        pthread_join(thread, NULL);
    return caller.complete && (!split || other.complete);
}

static bool open_view(void *self, size_t band, FM_StillReadView *read, FM_StillWriteView *write)
{
    (void)band;
    if (read)
        *read = FM_StillExr2ReadView(self, read->rect);
    if (write)
        *write = FM_StillExr2WriteView(self, write->rect);
    if (read && original) {
        const FM_StillExr2Picture *current = self;
        read->stride = 2u * current->width;
        read->pixels = original + read->rect.y * read->stride + 2u * read->rect.x;
    }
    atomic_fetch_add(&opened_views, 1);
    if (native_view && options.native_packing)
        atomic_fetch_add(&native_views, 1);
    return true;
}

static bool close_view(void *self, size_t band, const FM_StillWriteView *written)
{
    (void)self;
    (void)band;
    if (written) {
        size_t count = atomic_fetch_add(&writes, 1) + 1;
        return !options.stop_after_writes || count < options.stop_after_writes;
    }
    return true;
}

FM_StillChain *FM_StillTestStart(FM_StillTestOptions configuration)
{
    static const FM_StillExr2Ops operations = {
        .acquire = acquire, .release = release,
    };
    options = configuration;
    picture = (FM_StillExr2Picture){
        .ops = &operations, .pixels = raster, .stride = STRIDE,
        .width = FM_STILL_TEST_WIDTH, .height = HEIGHT,
    };
    static FM_StillProvider provider = {
        .allocate_state = allocate_state, .release_state = release_state,
        .reserve_scratch = reserve, .scratch_slot = slot, .release_scratch = release_scratch,
        .band_rows = band_rows, .next_frontier = next_frontier, .walk = walk,
        .begin = begin, .open = open_view, .close = close_view, .end = end,
        .gather = FM_StillGather, .change_band = FM_StillChangeBands,
    };
    provider.offers_raw_conversion = options.raw_conversion;
    chain = (FM_StillChain){
        .provider = &provider, .self = &picture, .entries = entries,
        .capacity = options.capacity ? options.capacity : sizeof(entries) / sizeof(entries[0]),
    };
    for (uint32_t row = 0; row < HEIGHT; ++row)
        for (uint32_t i = 0; i < ROW; ++i)
            raster[row * STRIDE + i] = 10 + row * ROW + i;
    atomic_store(&opened_views, 0);
    atomic_store(&native_views, 0);
    atomic_store(&writes, 0);
    live_leases = stopped_leases = 0;
    return &chain;
}

FM_StillResult FM_StillTestOffer(FM_StillReceipt *receipt, const FM_StillShot *shot,
                                const FM_StillDescription *description)
{
    return FM_StillOffer(&chain, receipt, shot, description);
}

static bool finish_raster(void *context, bool completed)
{
    (void)context;
    size_t count = atomic_fetch_add(&writes, 1) + 1;
    return completed && (!options.stop_after_writes || count < options.stop_after_writes);
}

static bool rows_raster(void *context, const FM_StillRowWork *work)
{
    (void)context;
    FM_StillWriteView view = FM_StillExr2WriteView(&picture, work->rect);
    FM_StillApplyRows(work, &view);
    return true;
}

FM_StillResult FM_StillTestRaster(const FM_StillPass *pass, const FM_StillShot *shot,
                                 const FM_StillDescription *description)
{
    static const FM_StillExr2Ops operations = {
        .acquire = acquire, .release = release, .finish = finish_raster, .run_rows = rows_raster,
    };
    picture.ops = &operations;
    return FM_StillRunExr2Raster(&picture, pass, shot, description);
}

void FM_StillTestRead(uint8_t pixels[FM_STILL_TEST_BYTES])
{
    for (size_t row = 0; row < HEIGHT; ++row)
        memcpy(pixels + ROW * row, raster + STRIDE * row, ROW);
}

FM_StillTestStats FM_StillTestObserve(void)
{
    return (FM_StillTestStats){atomic_load(&opened_views), atomic_load(&native_views),
                              atomic_load(&writes), live_leases, stopped_leases};
}

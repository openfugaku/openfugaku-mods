#define _POSIX_C_SOURCE 200112L
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "fm_still_fixture.h"

enum { ROW = FM_STILL_TEST_ROW_BYTES, HEIGHT = FM_STILL_TEST_HEIGHT, STRIDE = ROW + 7 };

typedef struct {
    uint8_t read[HEIGHT * STRIDE];
    uint8_t write[HEIGHT * STRIDE];
} BandViews;

typedef struct {
    void *slots[FM_STILL_MAX_SCRATCH][HEIGHT];
} ScratchLease;

typedef struct {
    FM_StillTestOptions options;
    FM_StillProvider provider;
    FM_StillChain chain;
    FM_StillEntry entries[16];
    uint8_t raster[HEIGHT][ROW];
    uint8_t original[HEIGHT][ROW];
    BandViews views[HEIGHT];
    FM_StillAccess access;
    bool native_view;
    atomic_size_t opened_views, native_views, writes;
    size_t live_leases, stopped_leases;
} SyntheticPicture;

static SyntheticPicture host;
static const FM_StillPacking canonical = {0, 1, 2, 3};
static const FM_StillPacking native = {2, 0, 3, 1};

static void reorder(uint8_t *dest, FM_StillPacking dest_order,
                    const uint8_t *src, FM_StillPacking source_order)
{
    for (size_t i = 0; i < ROW; i += 4) {
        dest[i + dest_order.y0] = src[i + source_order.y0];
        dest[i + dest_order.y1] = src[i + source_order.y1];
        dest[i + dest_order.cb] = src[i + source_order.cb];
        dest[i + dest_order.cr] = src[i + source_order.cr];
    }
}

static FM_StillPacking raster_order(const SyntheticPicture *picture)
{
    return picture->options.native_packing ? native : canonical;
}

static void *allocate_state(void *self, size_t bytes, size_t alignment)
{
    (void)self;
    if (alignment < sizeof(void *))
        alignment = sizeof(void *);
    void *memory;
    return posix_memalign(&memory, alignment, bytes) ? NULL : memory;
}

static void release_state(void *self, void *state)
{
    (void)self;
    free(state);
}

static void free_lease(ScratchLease *lease)
{
    for (size_t index = 0; index < FM_STILL_MAX_SCRATCH; ++index)
        for (size_t band = 0; band < HEIGHT; ++band)
            free(lease->slots[index][band]);
    free(lease);
}

static void *reserve_scratch(void *self, const FM_StillScratchSpec *spec, const size_t *sizes,
                             size_t count, size_t bands)
{
    SyntheticPicture *picture = self;
    if (bands > HEIGHT)
        return NULL;

    ScratchLease *lease = calloc(1, sizeof(*lease));
    if (!lease)
        return NULL;

    for (size_t index = 0; index < count; ++index) {
        if (!sizes[index])
            continue;
        size_t instances = spec[index].per_band ? bands : 1;
        for (size_t band = 0; band < instances; ++band) {
            if (!picture->options.scratch_ceiling || sizes[index] <= picture->options.scratch_ceiling)
                lease->slots[index][band] = allocate_state(self, sizes[index], spec[index].alignment);
            if (!lease->slots[index][band]) {
                free_lease(lease);
                return NULL;
            }
        }
    }
    ++picture->live_leases;
    return lease;
}

static void *scratch_slot(void *self, void *opaque, size_t index, size_t band)
{
    (void)self;
    const ScratchLease *lease = opaque;
    return lease->slots[index][band];
}

static void release_scratch(void *self, void *lease, FM_StillOutcome outcome)
{
    SyntheticPicture *picture = self;
    --picture->live_leases;
    picture->stopped_leases += outcome == FM_STILL_STOPPED;
    free_lease(lease);
}

static uint32_t band_rows(void *self, const FM_StillDescription *desc)
{
    const SyntheticPicture *picture = self;
    (void)desc;
    return picture->options.band_rows;
}

static uint32_t next_frontier(void *self, uint32_t previous, uint32_t height)
{
    const SyntheticPicture *picture = self;
    uint32_t increment = picture->options.band_rows;
    return increment < height - previous ? previous + increment : height;
}

typedef struct {
    size_t bands, first, stride;
    bool reverse, complete;
    FM_StillWorkFn run;
    void *work;
} Walk;

static void *walk_worker(void *opaque)
{
    Walk *walk = opaque;
    walk->complete = true;
    for (size_t index = walk->first; index < walk->bands; index += walk->stride) {
        size_t band = walk->reverse ? walk->bands - 1 - index : index;
        if (!walk->run(walk->work, band)) {
            walk->complete = false;
            break;
        }
    }
    return NULL;
}

static bool walk(void *self, size_t bands, FM_StillWorkFn run, void *work)
{
    const SyntheticPicture *picture = self;
    bool reverse = picture->options.reverse_bands;
    bool split = picture->options.workers > 1 && bands > 1;
    Walk first = {bands, 0, split ? 2u : 1u, reverse, false, run, work};
    if (!split) {
        walk_worker(&first);
        return first.complete;
    }

    Walk second = {bands, 1, 2, reverse, false, run, work};
    pthread_t worker;
    if (pthread_create(&worker, NULL, walk_worker, &second))
        return false;
    walk_worker(&first);
    pthread_join(worker, NULL);
    return first.complete && second.complete;
}

static bool begin(void *self, FM_StillAccess access, bool accepts_native)
{
    SyntheticPicture *picture = self;
    picture->access = access;
    picture->native_view = accepts_native && picture->options.native_packing;
    if (access == FM_STILL_READ_ORIGINAL)
        memcpy(picture->original, picture->raster, sizeof(picture->original));
    return true;
}

static bool open_view(void *self, size_t band, FM_StillReadView *read, FM_StillWriteView *write)
{
    SyntheticPicture *picture = self;
    BandViews *local = &picture->views[band];
    FM_StillPacking source_order = raster_order(picture);
    atomic_fetch_add(&picture->opened_views, 1);
    if (read) {
        read->pixels = local->read;
        read->stride = STRIDE;
        read->packing = canonical;
        for (uint32_t row = 0; row < read->rect.height; ++row) {
            uint32_t y = read->rect.y + row;
            const uint8_t *src = picture->access == FM_STILL_READ_ORIGINAL ?
                picture->original[y] : picture->raster[y];
            reorder(local->read + row * STRIDE, canonical, src, source_order);
        }
    }
    if (write) {
        write->pixels = local->write;
        write->stride = STRIDE;
        write->packing = picture->native_view ? native : canonical;
        if (picture->native_view)
            atomic_fetch_add(&picture->native_views, 1);
        for (uint32_t row = 0; row < write->rect.height; ++row)
            reorder(local->write + row * STRIDE, write->packing, picture->raster[write->rect.y + row], source_order);
    }
    return true;
}

static bool close_view(void *self, size_t band, const FM_StillWriteView *write)
{
    SyntheticPicture *picture = self;
    if (!write)
        return true;
    FM_StillPacking dest_order = raster_order(picture);
    for (uint32_t row = 0; row < write->rect.height; ++row)
        reorder(picture->raster[write->rect.y + row], dest_order,
                picture->views[band].write + row * STRIDE, write->packing);
    size_t committed = atomic_fetch_add(&picture->writes, 1) + 1;
    return !picture->options.stop_after_writes || committed < picture->options.stop_after_writes;
}

static bool end(void *self, bool completed)
{
    (void)self;
    return completed;
}

FM_StillChain *FM_StillTestStart(FM_StillTestOptions options)
{
    host.options = options;
    host.provider = (FM_StillProvider){
        .gather = FM_StillGather, .change_band = FM_StillChangeBands,
        .offers_raw_conversion = options.raw_conversion,
        .allocate_state = allocate_state, .release_state = release_state,
        .reserve_scratch = reserve_scratch, .scratch_slot = scratch_slot, .release_scratch = release_scratch,
        .band_rows = band_rows, .walk = walk, .next_frontier = next_frontier,
        .begin = begin, .open = open_view, .close = close_view, .end = end,
    };
    size_t capacity = sizeof(host.entries) / sizeof(host.entries[0]);
    if (options.capacity && options.capacity < capacity)
        capacity = options.capacity;
    host.chain = (FM_StillChain){.provider = &host.provider, .self = &host, .entries = host.entries,
                                .capacity = capacity};
    atomic_store(&host.opened_views, 0);
    atomic_store(&host.native_views, 0);
    atomic_store(&host.writes, 0);
    host.live_leases = 0;
    host.stopped_leases = 0;

    FM_StillPacking order = raster_order(&host);
    for (uint32_t row = 0; row < HEIGHT; ++row) {
        uint8_t source[ROW];
        for (uint32_t i = 0; i < ROW; ++i)
            source[i] = 10 + row * ROW + i;
        reorder(host.raster[row], order, source, canonical);
    }
    return &host.chain;
}

FM_StillResult FM_StillTestOffer(FM_StillReceipt *receipt, const FM_StillShot *shot,
                                const FM_StillDescription *description)
{
    return FM_StillOffer(&host.chain, receipt, shot, description);
}

void FM_StillTestRead(uint8_t pixels[FM_STILL_TEST_BYTES])
{
    for (size_t row = 0; row < HEIGHT; ++row)
        reorder(pixels + ROW * row, canonical, host.raster[row], raster_order(&host));
}

FM_StillTestStats FM_StillTestObserve(void)
{
    return (FM_StillTestStats){
        atomic_load(&host.opened_views), atomic_load(&host.native_views), atomic_load(&host.writes),
        host.live_leases, host.stopped_leases,
    };
}

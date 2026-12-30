#define _POSIX_C_SOURCE 200112L
#include <stdlib.h>
#include <string.h>

#include "fm_still_fixture.h"
#include "../xpp/include/xpp_still_picture.h"

enum { ROW = FM_STILL_TEST_ROW_BYTES, HEIGHT = FM_STILL_TEST_HEIGHT, STRIDE = ROW + 8 };

static uint8_t raster[HEIGHT * STRIDE];
static FM_StillXppPicture picture;
static FM_StillChain chain;
static FM_StillProvider provider;
static FM_StillEntry entries[16];
static FM_StillTestOptions options;
static size_t opened_views, native_views, writes;
static size_t live_leases, stopped_leases;

static void *acquire(void *context, FM_StillXppMemory kind, size_t bytes, size_t alignment)
{
    (void)context;
    if (kind == FM_STILL_XPP_SCRATCH && options.scratch_ceiling && bytes > options.scratch_ceiling)
        return NULL;
    if (alignment < sizeof(void *))
        alignment = sizeof(void *);
    void *storage;
    if (posix_memalign(&storage, alignment, bytes))
        return NULL;
    live_leases += kind == FM_STILL_XPP_SCRATCH;
    return storage;
}

static void release(void *context, FM_StillXppMemory kind, void *storage, FM_StillOutcome outcome)
{
    (void)context;
    if (kind == FM_STILL_XPP_SCRATCH) {
        --live_leases;
        stopped_leases += outcome == FM_STILL_STOPPED;
    }
    free(storage);
}

static bool observe_view(void *context, bool opened, bool written, bool native)
{
    (void)context;
    if (opened) {
        ++opened_views;
        if (native && options.native_packing)
            ++native_views;
    } else if (written) {
        size_t count = ++writes;
        return !options.stop_after_writes || count < options.stop_after_writes;
    }
    return true;
}

FM_StillChain *FM_StillTestStart(FM_StillTestOptions configuration)
{
    static const FM_StillXppOps operations = {
        .acquire = acquire, .release = release, .view = observe_view,
    };
    options = configuration;
    picture = (FM_StillXppPicture){
        .ops = &operations, .pixels = raster, .stride = STRIDE,
        .width = FM_STILL_TEST_WIDTH, .height = HEIGHT, .strip_rows = options.band_rows,
        .native_packing = options.native_packing ? (FM_StillPacking){1, 3, 0, 2}
                                                 : (FM_StillPacking){0, 1, 2, 3},
    };
    provider = options.raw_conversion ? FM_StillXppConversionProvider : FM_StillXppProvider;
    chain = (FM_StillChain){
        .provider = &provider, .self = &picture, .entries = entries,
        .capacity = options.capacity ? options.capacity : sizeof(entries) / sizeof(entries[0]),
    };
    FM_StillPacking packing = picture.native_packing;
    const uint8_t order[] = {packing.y0, packing.y1, packing.cb, packing.cr};
    memset(raster, 0xa5, sizeof(raster));
    for (uint32_t row = 0; row < HEIGHT; ++row)
        for (uint32_t i = 0; i < ROW; i += 4)
            for (uint32_t component = 0; component < 4; ++component)
                raster[row * STRIDE + i + order[component]] = 10 + row * ROW + i + component;
    opened_views = native_views = writes = 0;
    live_leases = stopped_leases = 0;
    return &chain;
}

FM_StillResult FM_StillTestOffer(FM_StillReceipt *receipt, const FM_StillShot *shot,
                                const FM_StillDescription *description)
{
    return FM_StillXppOffer(&chain, receipt, shot, description);
}

void FM_StillTestRead(uint8_t pixels[FM_STILL_TEST_BYTES])
{
    FM_StillPacking packing = picture.native_packing;
    const uint8_t order[] = {packing.y0, packing.y1, packing.cb, packing.cr};
    for (size_t row = 0; row < HEIGHT; ++row)
        for (size_t i = 0; i < ROW; i += 4)
            for (size_t component = 0; component < 4; ++component)
                pixels[row * ROW + i + component] = raster[row * STRIDE + i + order[component]];
}

FM_StillTestStats FM_StillTestObserve(void)
{
    return (FM_StillTestStats){opened_views, native_views, writes, live_leases, stopped_leases};
}

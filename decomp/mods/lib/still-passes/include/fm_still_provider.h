#ifndef FM_STILL_PASSES_PROVIDER_H
#define FM_STILL_PASSES_PROVIDER_H

#include "fm_still_feature.h"

typedef enum {
    FM_STILL_UNOFFERED, FM_STILL_RUNNING, FM_STILL_UNCHANGED,
    FM_STILL_APPLIED, FM_STILL_WITHHELD
} FM_StillResult;

/* One zero-initialized receipt per developed picture, retained across its
 * encodes and retired when the source is released. Serialize offers for one
 * receipt and callbacks for a single provider picture. A provider must withhold
 * the picture after WITHHELD (including a reentrant offer returning RUNNING).
 * Encoder demand belongs to encoder and uses the same shot identity. */
typedef struct { FM_StillResult result; } FM_StillReceipt;

typedef enum {
    FM_STILL_READ, FM_STILL_WRITE, FM_STILL_READ_ORIGINAL
} FM_StillAccess;

typedef bool (*FM_StillWorkFn)(void *work, size_t band);
typedef struct {
    FM_StillRowsFn run;
    void *self;
    const void *state;
    FM_StillRect rect; /* the raster to walk: the whole raster, or kept for a per_pixel stage */
    void *slots[FM_STILL_MAX_SCRATCH];
    size_t scratch_count;
    FM_StillTile tile;
} FM_StillRowWork;

/* Always in its caller: core 1's caller is the one declared FM_CORE1_DISPATCH (exr2/stock.c). */
static inline __attribute__((always_inline)) void FM_StillApplyRows(const FM_StillRowWork *work, const FM_StillWriteView *view)
{
    work->run(work->self, work->state, view, (FM_StillScratch){work->slots, work->scratch_count});
}

struct FM_StillPassRun;
struct FM_StillChange;

typedef struct {
    bool offers_raw_conversion;

    void *(*allocate_state)(void *self, size_t bytes, size_t alignment);
    void (*release_state)(void *self, void *state);

    /* Reserve the whole schedule before any pixel callback so a denial skips
     * only this pass. Backing may overlap for disjoint inclusive lifetimes.
     * Each live nonzero slot has aligned storage. band == 0 for shared slots.
     * Storage still reachable by an abandoned worker must be quarantined. */
    void *(*reserve_scratch)(void *self, const FM_StillScratchSpec *, const size_t *bytes,
                             size_t count, size_t bands);
    void *(*scratch_slot)(void *self, void *lease, size_t index, size_t band);
    void (*release_scratch)(void *self, void *lease, FM_StillOutcome);

    /* Pick a nonzero logical band height. Keep the partition for this shot,
     * including when dispatch falls back to one worker. Dispatch each band
     * exactly once on success, with a barrier before returning. On failure,
     * drain callbacks before returning. Abandoned provider jobs can use only
     * isolated backing they own and must never publish writes after a stop. */
    uint32_t (*band_rows)(void *self, const FM_StillDescription *);
    bool (*walk)(void *self, size_t bands, FM_StillWorkFn, void *work);
    bool (*checkpoint)(void *self); /* optional yield and liveness check */
    uint32_t (*next_frontier)(void *self, uint32_t previous, uint32_t height);

    /* READ_ORIGINAL holds a coherent stage input until end, even as disjoint
     * writes are committed. Supply only the requested views. Their rects and
     * packing must match the request. A successful open always gets a close.
     * A sequential close publishes only rows advanced by the callback. A
     * retry can keep dirty rows pending until its next progress result.
     * Concurrency of open/close and slot lookup follows the provider's walk. */
    bool (*begin)(void *self, FM_StillAccess, bool accepts_native_packing);
    bool (*open)(void *self, size_t band, FM_StillReadView *read, FM_StillWriteView *write);
    bool (*close)(void *self, size_t band, const FM_StillWriteView *written);
    bool (*end)(void *self, bool completed);

    /* Providers opt into split analysis and coherent original rows independently. */
    bool (*gather)(const struct FM_StillPassRun *);
    bool (*change_band)(struct FM_StillChange *);

    /* Optional row-local traversal without per-band scratch. Dispatch a
     * disjoint partition of the requested raster and join before returning.
     * Returning false withholds the picture. */
    bool (*run_rows)(void *self, const FM_StillRowWork *);
} FM_StillProvider;

typedef struct {
    const FM_StillPass *pass;
    uint32_t owner, order;
    /* The declaration, NULL for a bare registration: the chain then latches
     * nothing and the shot's own settings are what the pass sees. */
    const FM_StillFeature *feature;
} FM_StillEntry;

/* A feature the user turned off has no passes. */
static inline bool FM_StillVisible(const FM_StillFeature *feature)
{
    return !feature || !feature->hidden || !feature->hidden(feature->owner);
}

struct FM_StillChain {
    const FM_StillProvider *provider;
    void *self;
    FM_StillEntry *entries;
    size_t capacity;
    size_t count;
    size_t refusals;
    bool sealed;
};

/* Set provider, self, entries and capacity at startup. While executing, the
 * chain is read-only and all picture state belongs to that offer. The provider
 * qualifies geometry and format at its seam before offering it. A published
 * result must be restored to the encoder's representation. */
FM_StillRegistration FM_StillInsert(FM_StillChain *, FM_StillEntry entry);

bool FM_StillGather(const struct FM_StillPassRun *);
bool FM_StillChangeBands(struct FM_StillChange *);

static inline bool FM_StillValidDescription(const FM_StillDescription *desc)
{
    const FM_StillRect *saved = &desc->saved, *kept = &desc->kept;
    return desc->width && !(desc->width & 1) && desc->height && desc->saved_scale_q12 &&
           saved->width && saved->height && saved->x < desc->width && saved->y < desc->height &&
           saved->width <= desc->width - saved->x && saved->height <= desc->height - saved->y &&
           !(kept->x & 31) && !(kept->width & 1) && kept->x <= saved->x && kept->y <= saved->y &&
           kept->width <= desc->width - kept->x && kept->height <= desc->height - kept->y &&
           saved->x + saved->width <= kept->x + kept->width && saved->y + saved->height <= kept->y + kept->height;
}

FM_StillResult FM_StillOffer(FM_StillChain *, FM_StillReceipt *, const FM_StillShot *,
                            const FM_StillDescription *);

#endif

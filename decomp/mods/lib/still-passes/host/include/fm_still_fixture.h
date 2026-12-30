#ifndef FM_STILL_PASSES_FIXTURE_H
#define FM_STILL_PASSES_FIXTURE_H

#include "../../include/fm_still_provider.h"

enum {
    FM_STILL_TEST_WIDTH = 8,
    FM_STILL_TEST_HEIGHT = 7,
    FM_STILL_TEST_ROW_BYTES = FM_STILL_TEST_WIDTH * 2,
    FM_STILL_TEST_BYTES = FM_STILL_TEST_ROW_BYTES * FM_STILL_TEST_HEIGHT,
    FM_STILL_TEST_HIDDEN_OWNER = 90
};

typedef struct {
    uint32_t band_rows;
    unsigned workers;
    bool reverse_bands;
    bool native_packing;
    bool raw_conversion;
    size_t capacity;
    size_t scratch_ceiling; /* zero means no artificial limit */
    size_t stop_after_writes; /* zero means no injected stop */
} FM_StillTestOptions;

typedef struct {
    size_t opened_views, native_views, writes, live_leases, stopped_leases;
} FM_StillTestStats;

/* Provider-specific fixture adapter. Start loads the same raster
 * for every provider. Read returns canonical bytes for assertions. */
FM_StillChain *FM_StillTestStart(FM_StillTestOptions);
FM_StillResult FM_StillTestOffer(FM_StillReceipt *, const FM_StillShot *,
                                const FM_StillDescription *);
#ifdef FM_STILL_TEST_EXR2
FM_StillResult FM_StillTestRaster(const FM_StillPass *, const FM_StillShot *, const FM_StillDescription *);
#endif
void FM_StillTestRead(uint8_t pixels[FM_STILL_TEST_BYTES]);
FM_StillTestStats FM_StillTestObserve(void);

/* The hidden owner's feature is turned off. */
static inline int FM_StillTestHidden(unsigned int owner)
{
    return owner == FM_STILL_TEST_HIDDEN_OWNER;
}
static inline FM_StillRegistration FM_StillTestAdd(FM_StillChain *chain, uint32_t owner, uint32_t key,
                                                   const FM_StillPass *pass)
{
    static const FM_StillFeature hidden = {.owner = FM_STILL_TEST_HIDDEN_OWNER, .hidden = FM_StillTestHidden};
    return FM_StillInsert(chain, (FM_StillEntry){
        .pass = pass, .owner = owner, .order = key, .feature = FM_StillTestHidden(owner) ? &hidden : NULL});
}

#endif

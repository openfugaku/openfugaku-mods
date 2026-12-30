#ifndef FM_STILL_XPP_PICTURE_H
#define FM_STILL_XPP_PICTURE_H

#include "../../include/fm_still_provider.h"
#include "../../include/fm_still_scratch.h"

typedef enum { FM_STILL_XPP_SCRATCH, FM_STILL_XPP_ORIGINAL } FM_StillXppMemory;
typedef struct {
    void *(*acquire)(void *, FM_StillXppMemory, size_t bytes, size_t alignment);
    void (*release)(void *, FM_StillXppMemory, void *, FM_StillOutcome);
    bool (*checkpoint)(void *);
    void (*maintain)(void *, uint32_t first, uint32_t end, bool invalidate);
    bool (*view)(void *, bool opened, bool written, bool native);
} FM_StillXppOps;

typedef struct {
    const FM_StillXppOps *ops;
    void *context;
    uint8_t *pixels;
    size_t stride;
    uint32_t width, height, strip_rows;
    FM_StillPacking native_packing;
    /* The stock seam can start with the plane already CPU-owned. */
    uint32_t cpu_rows;
    unsigned walks;
    bool canonical, rewritten;
    uint8_t *original;
    FM_StillScratchSlot slots[FM_STILL_MAX_SCRATCH];
    uint8_t state[64] __attribute__((aligned(8)));
} FM_StillXppPicture;

extern const FM_StillProvider FM_StillXppProvider;
extern const FM_StillProvider FM_StillXppConversionProvider;

/* Restore the input packing before handing the picture back to stock. */
FM_StillResult FM_StillXppOffer(FM_StillChain *, FM_StillReceipt *, const FM_StillShot *,
                               const FM_StillDescription *);

#endif

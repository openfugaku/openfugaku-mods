#ifndef FM_STILL_PASSES_H
#define FM_STILL_PASSES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct FM_StillChain FM_StillChain;

typedef enum { FM_STILL_CAPTURE, FM_STILL_RAW_CONVERSION } FM_StillOrigin;
typedef enum { FM_STILL_JPEG, FM_STILL_HEIF, FM_STILL_RAW_ONLY } FM_StillOutput;
typedef enum { FM_STILL_SINGLE, FM_STILL_CONTINUOUS } FM_StillDrive;
typedef enum { FM_STILL_COLOR_UNKNOWN, FM_STILL_SRGB, FM_STILL_ADOBE_RGB } FM_StillColor;

typedef struct {
    /* Identifies the developed picture to shot-scoped services such as encoder. */
    uintptr_t picture_id;
    FM_StillOrigin origin;
    FM_StillOutput output;
    FM_StillDrive drive;
    FM_StillColor encoding;
    FM_StillColor output_space;
    /* Immutable snapshots owned by the corresponding services or feature policy.
     * The provider latches all shot facts and feature settings before active. */
    const void *film;
    const void *development;
    const void *settings;
    /* The picture was changed by an earlier offer and is encoded again. Passes
     * are latched for services that need them at every encode, such as the
     * encoder's output budget, and never see its pixels. */
    bool encoded_again;
    /* The stock preview, offered before the same shot's main picture: a pass
     * keeps its per-shot draws for the main picture. One without a visible
     * result at 320 pixels returns no settings. */
    bool small;
    /* The provider's own handle for this picture, opaque to a feature. */
    const void *source;
} FM_StillShot;

typedef struct { uint32_t x, y, width, height; } FM_StillRect;

/* Packed 8-bit 4:2:2. Components are byte offsets within a four-byte pair.
 * Canonical packing is {0, 1, 2, 3} (Y0 Y1 Cb Cr). Only an opted-in row-local
 * stage can receive another permutation of those four bytes. */
typedef struct { uint8_t y0, y1, cb, cr; } FM_StillPacking;

typedef struct {
    uint32_t width, height;
    FM_StillRect saved;
    /* Retained digital-crop scale. Unity is 4096, including when there is
     * no digital enlargement. Saved enlargement is 4096 / saved_scale_q12. */
    uint32_t saved_scale_q12;
    /* Every pixel read after the chain: the encoder's samples through lens
     * correction (which runs in the image warp, after every pass) and their
     * filter, and the derivatives' reads. Contains saved. Outside it no
     * output byte depends on the plane, so a per_pixel stage skips it. */
    FM_StillRect kept;
} FM_StillDescription;

/* The pointer addresses the start of rect, whose y is the first logical row.
 * Stride and packing describe this view even when it uses a private buffer.
 * A cropped provider starts the offered raster at (0, 0). */
typedef struct {
    const uint8_t *pixels;
    size_t stride;
    FM_StillRect rect;
    FM_StillPacking packing;
} FM_StillReadView;

typedef struct {
    uint8_t *pixels;
    size_t stride;
    FM_StillRect rect;
    FM_StillPacking packing;
    uint32_t worker; /* index for a worker-local kernel cache during this callback */
    /* A split sequential stage's walk (FM_StillStage.margin): its first row,
     * and the original rows from rect.y + rect.height on (below_rows of them,
     * 2 * rect.width bytes apart) when another walk writes those rows. */
    uint32_t first;
    const uint8_t *below;
    uint32_t below_rows;
} FM_StillWriteView;

#define FM_STILL_MAX_SCRATCH 8

typedef enum { FM_STILL_GATHER, FM_STILL_SETTLE, FM_STILL_CHANGE } FM_StillPhase;

typedef struct {
    FM_StillPhase phase;
    uint16_t stage; /* zero outside CHANGE */
} FM_StillStep;

typedef struct {
    size_t bytes;
    size_t alignment; /* power of two */
    FM_StillStep first, last; /* inclusive */
    bool per_band;
} FM_StillScratchSpec;

/* Indexed in descriptor order. Slots outside their lifetime or with size zero
 * are NULL. Per-band slots follow the same logical band across split stages.
 * Gather sees only private slots. Merge sees those slots and the shared slots,
 * in ascending first-row order after gather's barrier. Shared slots in a
 * split change stage are read-only. Views and slots expire at callback return.
 * Prepared tables owned by a feature may be pinned via prepare and cleanup.
 * They are immutable while workers use them and revocable between runs. */
typedef struct {
    void *const *slots;
    size_t count;
} FM_StillScratch;

typedef enum { FM_STILL_APPLY, FM_STILL_AGAIN, FM_STILL_SKIP } FM_StillSettle;
typedef enum { FM_STILL_PROGRESS, FM_STILL_RETRY, FM_STILL_WAIT, FM_STILL_DONE } FM_StillAdvance;
typedef enum { FM_STILL_COMPLETED, FM_STILL_DECLINED, FM_STILL_STOPPED } FM_StillOutcome;

typedef struct {
    FM_StillAdvance action;
    uint32_t done;
} FM_StillProgress;

/* Row-local and ordered steps use the same signature. Row-local output depends
 * only on its own row and per-picture state. Ordered runs once on the raster. */
typedef void (*FM_StillRowsFn)(void *self, const void *state, const FM_StillWriteView *,
                              FM_StillScratch);
typedef void (*FM_StillBandFn)(void *self, const void *state, const FM_StillReadView *original,
                              const FM_StillWriteView *output, FM_StillScratch);
/* The view covers [done, frontier). PROGRESS increases done. RETRY and WAIT
 * keep done fixed and request the same or a larger frontier, respectively.
 * DONE must report height at the final frontier, where RETRY is still valid.
 * An empty view at a retry or completion has a NULL pixel pointer. */
typedef FM_StillProgress (*FM_StillSequentialFn)(void *self, void *state,
                                                const FM_StillWriteView *, FM_StillScratch);

/* A row-local stage's wish for this picture: views of `rows` rows of `width`
 * pixels (a multiple of 16) rather than whole rows. rows 0: whole rows only. Else a provider
 * may hand it any rectangle, whole rows too. */
typedef struct { uint32_t rows, width; } FM_StillTile;
typedef FM_StillTile (*FM_StillTileFn)(void *self, const void *state);

typedef enum {
    FM_STILL_ROW_LOCAL, FM_STILL_BAND, FM_STILL_ORDERED, FM_STILL_SEQUENTIAL
} FM_StillStageKind;

typedef struct {
    FM_StillStageKind kind;
    /* BAND: original rows above and below the output. SEQUENTIAL: nonzero
     * lets the provider split the stage into walks over disjoint row ranges
     * that may run at once. A walk of rows first..last-1 writes only them, in
     * place, top to bottom, and reads only rows within margin of them; it
     * reads rows above first in its first call only, and writes at most
     * margin rows a call. Each walk has its own per-band scratch, and any
     * split must give the bytes of one walk. */
    uint32_t margin;
    bool accepts_native_packing; /* ROW_LOCAL only */
    /* ROW_LOCAL only: each output pixel depends only on that pixel, its row
     * number and per-picture state, so the stage walks only the description's
     * kept pixels. Its views then start at a column that is a multiple of 32
     * (lut3d's 8-word spans stay where a whole row puts them). */
    bool per_pixel;
    union {
        FM_StillRowsFn rows;
        FM_StillBandFn band;
        FM_StillSequentialFn sequential;
    } run;
    FM_StillTileFn tile;         /* ROW_LOCAL only. Omitted: whole rows */
} FM_StillStage;

/* Registered descriptors and their stage and scratch declarations live for
 * the chain's lifetime. Callbacks may be omitted; active is required.
 * Split callbacks must produce the same bytes for every split and worker
 * count. Effects with two positions register two descriptors and use
 * feature-owned shot state initialized to an empty default. */
typedef struct {
    void *self;
    size_t state_bytes; /* zero or a small, zero-initialized object */
    size_t state_alignment; /* power of two when state_bytes is nonzero */
    const FM_StillScratchSpec *scratch;
    size_t scratch_count;
    const FM_StillStage *stages;
    uint16_t stage_count;

    /* Conservative and pixel-free. Returns false for an unsupported context. */
    bool (*active)(void *self, const FM_StillShot *);
    /* Metadata only, in chain order. scratch_bytes starts with the declared
     * sizes and can be adjusted for this description. A false return declines. */
    bool (*prepare)(void *self, const FM_StillShot *, const FM_StillDescription *,
                    void *state, size_t *scratch_bytes);
    void (*gather)(void *self, const void *state, const FM_StillReadView *, FM_StillScratch);
    void (*merge)(void *self, void *state, const FM_StillRect *band, FM_StillScratch);
    /* An analysis that reads rows in ascending order. The view covers rows [0, frontier) of a
     * picture height rows high; frontier grows with each call and reaches height before settle.
     * A provider can call it while the preceding pass still changes the rows below. */
    void (*observe)(void *self, void *state, const FM_StillReadView *, uint32_t height, FM_StillScratch);
    /* settle reads no pixels: a provider can call it before the preceding pass has finished. */
    bool settle_without_pixels;
    /* prepare reads what the preceding passes left behind, so they must have finished. */
    bool prepare_after_preceding;
    /* Read-only whole picture at this pass's position, after the gather barrier. */
    FM_StillSettle (*settle)(void *self, void *state, const FM_StillReadView *, FM_StillScratch);
    /* Exactly once after preparation (including implicit preparation when the
     * callback is omitted), even after a decline or stop. No pixel or scratch
     * view is live here. */
    void (*cleanup)(void *self, void *state, FM_StillOutcome);
} FM_StillPass;

typedef enum {
    FM_STILL_REGISTERED, FM_STILL_DUPLICATE, FM_STILL_INVALID,
    FM_STILL_KEY_TAKEN, FM_STILL_FULL, FM_STILL_REGISTRATION_CLOSED
} FM_StillRegistration;

/* Startup only. The feature owner is a nonzero feature ID. The order key comes
 * from look policy. A feature declares its pass with fm_still_feature.h. */
FM_StillRegistration FM_StillRegister(FM_StillChain *, uint32_t owner, uint32_t order,
                                      const FM_StillPass *);
bool FM_StillOffersRawConversion(const FM_StillChain *);

#endif

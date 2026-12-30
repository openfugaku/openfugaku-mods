/* CPU film grain on the developed Y0 Y1 Cb Cr plane, luma only, on the EXR II bodies: the X100VI's grain,
 * SMALL and LARGE read from ../store.c's store of its law. This file holds the
 * law's constants, fitted to these bodies' JPEG path, and the entry points of x70_grain.h.
 *
 * Amplitude. A 16-level amplitude per luma level. Levels 0
 * and 15 (Y < 16, Y >= 240) get no grain, so black and white stay exact. Both luma samples of a group use Y0's level.
 * The plane must be passed through its cached view. */
#include "x70mod.h"
#include "x70_grain.h"
#include "fm_caches.h"
#include "grain_shared.h"

/* The X100VI's look: constant data for the store.
 * Bands: 0 unzoomed, 1 at 35 mm, 2 at 50 mm (x70_grain_prepare's zoom). Kernels are by SIZE: the X100VI's
 * five-tap taps along both axes (Q7, shifted right 7 after both passes). store_amplitude_q8: relative amplitude at
 * the center of each luma level, Q8, 256 at level 8; levels 0 and 15 are 0. Strengths are in sixteenths of an output
 * luma code of sd (the X100VI's per-pixel law). */
#define X100VI_LARGE {GRAIN_X100VI_LARGE_K0, GRAIN_X100VI_LARGE_K1, GRAIN_X100VI_LARGE_K2}
/* The X100VI's kernels (keys 0xd40e..0xd410 through selectors 0xd423..0xd428): SMALL selects the built-in
 * identity, here {128, -13, 6} against this body's JPEG low-pass (film-grain SMALL_Q8; the store's SMALL takes
 * small_store instead), LARGE and the unused third size (the probe's LARGE) selector 1. The zoomed bands are
 * fitted on the host (tools/film_grain/zoom.py, the same engine) so the saved grain's sd, half-width, lag 1 to
 * 3 autocorrelation and radial spectrum match 28 mm's, LARGE's on every body's own 28 mm taps (taps.c); negative taps make a slightly high-pass template, and the
 * upscale's duplicated pixels add back the lost correlation. SMALL cannot be matched exactly at 50 mm: 28 mm SMALL
 * is nearly independent per pixel, finer than the zoomed window's pixels. */
static const short kernels[3][4][3] = {
    {{0, 0, 0}, {128, -13, 6}, X100VI_LARGE, X100VI_LARGE},
    {{0, 0, 0}, {64, -19, 5}, {64, 40, 6}, {64, 40, 6}},
    {{0, 0, 0}, {64, -19, 8}, {64, 32, -14}, {64, 32, -14}},
};
/* LARGE from the store, fitted to the X100VI's PROVIA LARGE JPEGs through this body's camera transfer:
 * its grain is strongest in the shadows, 0.98 of
 * ours at Y 16-48 against 0.91 at mid tones, and 6 values fit store.c's 7 table slots. Both sizes raised on the
 * X-E2S store sitting (2026-12-17), which saved LARGE at sd 6.13 / 2.83 (STRONG / WEAK) against the X100VI's
 * 6.9-7.5 / 3.3-3.7 and SMALL at 14.2 / 7.2 against 15.5 / 7.55: LARGE by 1.15, SMALL by 1.055. */
static const unsigned short store_amplitude_q8[X70_GRAIN_SIZE_LARGE + 1u][GRAIN_LEVELS] = {
    [X70_GRAIN_SIZE_SMALL] = {0, 270, 270, 270, 270, 270, 270, 270, 270, 270, 270, 270, 262, 246, 223, 0},
    [X70_GRAIN_SIZE_MEDIUM] = {0, 277, 277, 267, 267, 258, 258, 258, 258, 258, 258, 258, 258, 232, 216, 0},
};
/* SMALL per axis: this body's camera transfer low-passes rows and columns unequally. Fitted on the X-E2S tuned vs
 * tuned2 sitting (2026-12-18), a sharp wall shot with both earlier
 * kernels: the X-E2S resamples after the grain pass with a shift that grows away from the frame's center, so lag 1
 * runs from about 0 at the center to 0.3 at the edges. Rows {128, -10, 3} and columns {128, -8, 2} match the X100VI's lag 1 / 2 (dscf0314
 * PROVIA SMALL: 0.104 / -0.048 both ways) and radial spectrum averaged over the frame, predicted 0.086 / -0.070
 * and 0.078 / -0.064. The zoomed bands are refitted to them on the host (tools/film_grain/test_zoom.py). */
static const short small_store[3][2][3] = {
    {{128, -10, 3}, {128, -8, 2}},
    {{64, -15, 5}, {64, -15, 0}},
    {{64, -28, 10}, {64, -14, 6}},
};
/* Set by the last prepare: rows come from store.c's store (SMALL and LARGE, the engine's MEDIUM, at every zoom: the
 * template's seams and 8 bins would cost LARGE a tenth of its lag-1 correlation and part of its low frequencies). */
static unsigned int store_active FM_CROSS_CORE;
/* Core 1's row stage reads it (decomp/mods/CROSS_CORE.md); prepare and release clean it after each write. */
FM_CORE1_INPUT(store_active, x70_grain_prepare);
FM_CORE1_INPUT(store_active, FM_StillRunRowStage);
#define STORE_SIZES (1u << X70_GRAIN_SIZE_SMALL | 1u << X70_GRAIN_SIZE_MEDIUM)

/* LARGE at `strength`, already through the body's gain, and a pair of SMALL grain (its own strength) as one pass:
 * the strength of both variances, and the pair's share of it (Q15). Each size's amplitude at mid tones brings the
 * pair into LARGE's units. */
static unsigned int mix_pair(unsigned int strength, unsigned int pair, unsigned int *white)
{
    const unsigned int large = store_amplitude_q8[X70_GRAIN_SIZE_MEDIUM][GRAIN_LEVELS / 2u];
    const unsigned int extra = (pair * store_amplitude_q8[X70_GRAIN_SIZE_SMALL][GRAIN_LEVELS / 2u] + large / 2u) / large;
    const unsigned int total = strength * strength + extra * extra;
    unsigned int bit = 1u << 30, value = total, root = 0;
    *white = 0;
    if (!extra)
        return strength;
    *white = (extra * extra << 14) / total * 2u;         /* 32-bit: a pair is under 32 codes of sd (511) */
    while (bit) {                         /* the integer square root */
        if (value >= root + bit) { value -= root + bit; root = (root >> 1) + bit; }
        else root >>= 1;
        bit >>= 2;
    }
    return root;
}

static int store_prepare(unsigned int strength, unsigned int size, unsigned int band, unsigned int seed,
                         unsigned int soft, unsigned int pair)
{
    unsigned int white = 0;
    short taps[3];
    const short *kernel = kernels[band][size], *columns = kernel;
    if (size == X70_GRAIN_SIZE_MEDIUM) {
        /* LARGE: the body's taps at 28 mm, and its gain at every zoom (the zoomed kernels keep the 28 mm grain's sd
         * through the upscale). */
        strength = mix_pair((strength * grain_large_taps(soft != 0, taps) + 128u) >> 8, pair, &white);
        if (!band)
            kernel = columns = taps;
    } else {
        kernel = small_store[band][0];
        columns = small_store[band][1];
    }
    return FM_GrainStore_prepare(seed, strength, store_amplitude_q8[size], kernel, columns,
                                 (band < 2 ? GRAIN_STORE_SHAPED : 0u) |
                                 (size == X70_GRAIN_SIZE_MEDIUM ? GRAIN_STORE_COARSE : 0u), white);
}

/* path: X70_GRAIN_PATH_*. lane: 0 or 1, one per core running at the same time. Any even width. */
void x70_grain_apply_view(unsigned int rows, unsigned int pitch, unsigned int width, unsigned int first,
                          unsigned int count, unsigned int size, unsigned int seed, unsigned int pairs,
                          unsigned int path, unsigned int lane)
{
    (void)size;
    (void)pairs;
    (void)seed;
    if (store_active)
        FM_GrainStore_tile(rows, pitch, width, first, count, 0, width, path, lane);
}

int FM_GrainTile_size(unsigned int *rows, unsigned int *width)
{
    *rows = FM_GRAIN_STORE_TILE_ROWS;
    *width = FM_GRAIN_STORE_TILE_WIDTH;
    return store_active != 0;
}

void x70_grain_apply_rows(unsigned int plane, unsigned int pitch, unsigned int width, unsigned int first,
                          unsigned int count, unsigned int size, unsigned int seed, unsigned int pairs,
                          unsigned int path, unsigned int lane)
{
    x70_grain_apply_view(plane + first * pitch, pitch, width, first, count, size, seed, pairs, path, lane);
}

/* Builds the store for (strength, size, zoom, pairs) and returns whether the
 * plane geometry is supported. Both cores may then run x70_grain_apply_rows. */
int x70_grain_prepare(unsigned int width, unsigned int strength, unsigned int size, unsigned int zoom,
                      unsigned int seed, unsigned int pairs, unsigned int soft, unsigned int pair)
{
    unsigned int band = !zoom || zoom >= 3700u ? 0u : zoom >= 2700u ? 1u : 2u;
    if (!strength || size < X70_GRAIN_SIZE_SMALL || size > X70_GRAIN_SIZE_LARGE || width / 2 > GRAIN_MAX_GROUPS ||
        width % 2 || !width || (pairs != 32 && pairs != 64))
        return 0;
    store_active = STORE_SIZES >> size & 1u;
    FM_Caches_transfer(&store_active, FM_CROSS_CORE_LINE, FM_CACHES_CLEAN, FM_CACHES_NONE);
    if (store_active)
        return store_prepare(strength, size, band, seed, soft, pair);
    FM_GrainStore_release();
    return 0;                             /* the probe's third size */
}

void x70_grain_release(void)
{
    store_active = 0;
    FM_Caches_transfer(&store_active, FM_CROSS_CORE_LINE, FM_CACHES_CLEAN, FM_CACHES_NONE);
    FM_GrainStore_release();
}

int x70_grain_want(const struct x70_grain_run *run)
{
    short taps[3];
    unsigned int white;
    if (!store_active || run->size != X70_GRAIN_SIZE_MEDIUM)
        return 0;
    (void)mix_pair((run->strength * grain_large_taps(run->soft != 0, taps) + 128u) >> 8, run->pair, &white);
    return FM_GrainStore_want(white);
}

void x70_grain_shot_done(void)
{
    if (store_active)
        FM_GrainStore_renew();
}

int x70_grain_core1_stopped(void)
{
    return FM_GrainStore_stopped();
}

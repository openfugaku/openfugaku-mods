#ifndef X70_GRAIN_H
#define X70_GRAIN_H

/* CPU film grain on the developed Y0 Y1 Cb Cr plane of an EXR II shot,
 * the X100VI's grain, luma only: SMALL and LARGE read in 128 x 128 regions
 * of a 256 x 256 store of its law (store.c). Bodies with a GRAIN EFFECT of their own use that
 * instead (film-grain/tests/test_native_grain.py). lib/still-passes' workers grain the rows on both
 * cores (x70_grain_rows); the caller owns the seam (which request, when) and
 * passes the cached view of the plane. */

/* Grain sizes: the X100VI's kernels for each (grain.c, kernels). The X100VI's
 * LARGE is its unused third size, which has MEDIUM's kernel. The menu maps
 * SMALL to SMALL and LARGE to MEDIUM. */
#define X70_GRAIN_SIZE_SMALL 1u
#define X70_GRAIN_SIZE_MEDIUM 2u
#define X70_GRAIN_SIZE_LARGE 3u

/* Variant bits (film-grain's timing builds): the 32-pair delta table (otherwise 64 pairs); no preload of the
 * plane. */
#define X70_GRAIN_VARIANT_TINY_TABLE 8u
#define X70_GRAIN_VARIANT_NO_PRELOAD 32u
#define X70_GRAIN_VARIANT_DEFAULT 0u

struct x70_grain_run {
    unsigned int plane;     /* cached view of the plane */
    unsigned int pitch, width, height;
    unsigned int strength;  /* sixteenths of a luma code of sd */
    unsigned int size;      /* X70_GRAIN_SIZE_* */
    unsigned int seed, variant;
    /* The encoder scales the plane up by 4096 / zoom afterwards (Q12; 0 or 4096: not at all), as the digital
     * teleconverter does at 35 and 50 mm: a finer grain kernel keeps the grain's size in the saved picture
     * (x70_grain_prepare). */
    unsigned int zoom;
    /* X100VI LARGE: 1 for the softer 28 mm taps of WEAK (and AUTO), 0 for STRONG's (lib/grain taps.c). By the
     * setting, not the strength: ISO lowers STRONG's strength into WEAK's range. */
    unsigned int soft;
    /* LARGE only: SMALL grain beside it, at this strength in SMALL's units, 0 for none. ACROS keeps its built-in pair
     * white beside LARGE grain, as the X100VI does: the pass runs at both variances, the pair's share independent
     * per pixel (store.c). */
    unsigned int pair;
};

/* A grained shot's kernel-timer counts (3 MHz, inferred), as film-grain
 * records them. */
struct x70_grain_result {
    unsigned int elapsed;      /* prebuild to the last row */
    unsigned int cache;        /* CPU0 cache maintenance */
    unsigned int loop;         /* CPU0 pixel loop */
    unsigned int geometry;     /* CPU0 L1 data-cache CCSIDR */
    unsigned int start;        /* absolute counts at entry */
};

/* Builds the store and table for run's strength, size
 * and variant so its rows start at the pixel loop. CPU0, not reentrant, never
 * while rows run. Returns 0 when the geometry or settings are unsupported or
 * the memory cannot be had (the shot is then not grained). The width must be
 * even, at most 4896. */
int x70_grain_prebuild(const struct x70_grain_run *run);

/* CPU0, while no rows are being grained: returns the memory the store (store.c) holds. The next prepare builds it
 * again. */
void x70_grain_release(void);
/* CPU0, after a grained shot's rows outside continuous drive: starts the store's renewal on core 1 when the shot
 * read the store. */
void x70_grain_shot_done(void);
/* CPU0, while no rows are being grained, when a still's development starts, with the run that still will have: core 1
 * builds its pair's share into the store now when the store lacks it and is free; otherwise the still's prepare builds
 * what is missing. Never waits. 1 when core 1 was asked. */
int x70_grain_want(const struct x70_grain_run *run);
/* 1 while core 1 has stopped in a store job and may still write the store (a fault): shots are not grained until
 * it has returned. */
int x70_grain_core1_stopped(void);

/* The fused traversal (lib/still-passes/exr2/workers): `count` rows of run's window from
 * window row `first`, in place at `rows` (`stride` apart), on lane 0 (CPU0)
 * or 1 (core 1), after x70_grain_prebuild(run) returned 1 on CPU0. */
void x70_grain_rows(const struct x70_grain_run *run, unsigned char *rows, unsigned int count, unsigned int stride,
                    unsigned int first, unsigned int lane);
/* After the prebuild: whether this run may also go in tiles, and the tile it runs fastest in (a multiple of 16 pixels
 * wide). Then FM_GrainTile_run grains `span` pixels of each row from the window's pixel `left`, both even and any
 * size, `pixels` being the first of them. The bytes are x70_grain_rows's. */
int FM_GrainTile_size(unsigned int *rows, unsigned int *width);
void FM_GrainTile_run(const struct x70_grain_run *run, unsigned char *pixels, unsigned int count, unsigned int stride,
                      unsigned int first, unsigned int left, unsigned int span, unsigned int lane);

/* Absolute kernel-timer counts (ticks * 30000 + elapsed part of the tick),
 * with the counter direction detected on first use. */
unsigned int x70_grain_timer_counts(unsigned int *ticks);

/* Hex lines in the plane's luma, top left from row 160, through the uncached alias. */
void x70_grain_status_stamp(unsigned int plane, unsigned int pitch, const unsigned int *values, unsigned int count);

/* Building blocks, for tests and the research probe. */
/* zoom (Q12, x70_grain_run.zoom): 0 or 4096 unzoomed; from 3700 down the store is filtered with a finer
 * kernel (35 mm), below 2700 finer again (50 mm), each chosen so the grain's correlation length after the
 * upscale matches the unzoomed grain's. */
int x70_grain_prepare(unsigned int width, unsigned int strength, unsigned int size, unsigned int zoom,
                      unsigned int seed, unsigned int pairs, unsigned int soft,
                      unsigned int pair);
/* Row paths for x70_grain_apply_rows: preloading the plane ahead, or not. */
#define X70_GRAIN_PATH_CACHED 0u
#define X70_GRAIN_PATH_NO_PRELOAD 1u
#define X70_GRAIN_PATHS 2u
void x70_grain_apply_rows(unsigned int plane, unsigned int pitch, unsigned int width, unsigned int first,
                          unsigned int count, unsigned int size, unsigned int seed, unsigned int pairs,
                          unsigned int path, unsigned int lane);
/* The view starts at logical row first, including when it is a private copy. */
void x70_grain_apply_view(unsigned int rows, unsigned int pitch, unsigned int width, unsigned int first,
                          unsigned int count, unsigned int size, unsigned int seed, unsigned int pairs,
                          unsigned int path, unsigned int lane);
extern unsigned int x70_grain_timer_direction;          /* 0 unknown, 1 up, 2 down */

#endif

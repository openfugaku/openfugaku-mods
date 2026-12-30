#ifndef X70_GRAIN_SHARED_H
#define X70_GRAIN_SHARED_H

/* What CPU0 builds in exr2/grain.c and store.c and reads while applying rows. */

#define GRAIN_LEVELS 16u
#define GRAIN_MAX_PAIRS 64u
#define GRAIN_NOISE_BINS 16u
#ifndef GRAIN_MAX_GROUPS                  /* the host engine measures a wider plane */
#define GRAIN_MAX_GROUPS 2448u            /* 4896 pixels */
#endif

/* x70_grain_table: bytes 0..15 map each luma level (Y0 >> 4) to a slot 1..15,
 * levels with the same deltas to the same slot; slot s holds PAIRS x
 * {positive, negative} words at s * PAIRS * 8 bytes. Levels 0 and 15 have no
 * grain, so 15 slots hold every distinct level. */
extern unsigned int x70_grain_table[GRAIN_LEVELS * GRAIN_MAX_PAIRS * 2];

/* The X100VI's LARGE kernel, Q7 taps at the centre, +-1 and +-2 along each axis (keys 0xd40e..0xd410), and its
 * sharpening stage's taps by squared radius 0, 1, 2, 4, 5, 8 (Q8, octant-symmetric 5 x 5): store.c's law. */
#define GRAIN_X100VI_LARGE_K0 48
#define GRAIN_X100VI_LARGE_K1 28
#define GRAIN_X100VI_LARGE_K2 12
#define GRAIN_X100VI_SHAPE_W0 256
#define GRAIN_X100VI_SHAPE_W1 12
#define GRAIN_X100VI_SHAPE_W2 (-11)
#define GRAIN_X100VI_SHAPE_W3 (-5)
#define GRAIN_X100VI_SHAPE_W4 (-7)
#define GRAIN_X100VI_SHAPE_W5 0

/* This body's LARGE taps at 28 mm and gain (Q8, on the strength), fitted through its JPEG path (taps.c, from the
 * target's grain_large_taps): soft 0 for STRONG, soft 1 for WEAK and AUTO (x70_grain_run.soft), where the camera's
 * rounding weighs more against the grain. Returns the gain. */
unsigned int grain_large_taps(unsigned int soft, short taps[3]);

/* X100VI SMALL and LARGE from a 256 x 256 store of the law, at every zoom (store.c). prepare builds the store for the
 * kernel's row and column taps and flags (GRAIN_STORE_*), when it has none for them, and returns 0, so the shot is
 * not grained, when its buffer cannot be had or a stalled renewal still holds it. white: the share of the variance
 * (Q15) that is independent per pixel. tile grains `span`
 * pixels of each of `count` rows, on lane 0 (CPU0) or 1 (core 1): rows is the address of plane row first's pixel
 * `left` (even, as span). The bytes do not depend on how the plane is divided. */
int FM_GrainStore_prepare(unsigned int seed, unsigned int strength, const unsigned short *amplitude,
                          const short *rows, const short *columns, unsigned int flags, unsigned int white);
#define GRAIN_STORE_SHAPED 1u     /* the X100VI's shape taps before the kernel */
#define GRAIN_STORE_COARSE 2u     /* the coarse layer's long periods (LARGE: the X100VI's LARGE holds them) */
void FM_GrainStore_tile(unsigned int rows, unsigned int pitch, unsigned int width, unsigned int first,
                        unsigned int count, unsigned int left, unsigned int span, unsigned int path,
                        unsigned int lane);
/* A claim of the shot's walk (lib/plane-bands): 16 rows of five regions, about the pixels of 2 whole rows, whose
 * time core 1 may mask interrupts for (test_store.py). Rows divide a region's, so a tile crosses none. */
#define FM_GRAIN_STORE_TILE_ROWS 16u
#define FM_GRAIN_STORE_TILE_WIDTH 640u
void FM_GrainStore_release(void);
/* CPU0: write back what core 1's rows read (the store's place, layout seed, table and seam blends). */
void FM_GrainStore_clean(void);
/* CPU0, after a grained shot: core 1 rebuilds the store from the shot's seed. */
void FM_GrainStore_renew(void);
/* CPU0, between shots: core 1 builds white's share into the store unless it has it; 1 when it was asked to. */
int FM_GrainStore_want(unsigned int white);
/* 1 while a stopped store job may still write the store: shots are not grained until it has returned. */
int FM_GrainStore_stopped(void);

#endif

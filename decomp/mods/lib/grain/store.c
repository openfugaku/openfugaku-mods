/* The X100VI's LARGE grain from a 256 x 256 store of its law.
 *
 * The X100VI filters independent uniform innovations, per pixel, with its sharpening stage (its shape
 * taps) and the five-tap kernel along both axes. A 64 x 64 template laid out in 32 x 32 blocks with
 * blended seams and quantized to 8 bins, as this library used before, loses part of that correlation and of its low frequencies. The store is
 * two 256 x 256 tori of the same law, independent realizations, 16 bins two to a byte. The plane is laid out in
 * 128 x 128 regions; each region reads one of the two at an offset, upright or upside down, hashed from the shot
 * seed and its position (rows stay rows, so SMALL's row and column taps keep their axes), and the first
 * GRAIN_STORE_SEAM columns and rows of each region cross-fade
 * with the left and upper neighbors' views continued (weights cos and sin, squares summing to 1, requantized to the
 * 16 bins). On a 6000 x 4000 plane this keeps the law's lag 1 and 2 correlation and its spectrum from 60 to 400 px,
 * and repeats far less than a 1024 x 1024 field read whole, which repeats exactly every 1024 px.
 *
 * Build. Innovations are uniform bytes from a generator seeded per row, mix(seed, row), so the rows the wrap needs
 * again are generated again rather than kept; the second torus takes the seed mixed with a constant. The rows stream through five-row rings: shape (5 x 5,
 * octant-symmetric), then the kernel along the row, then down the column. The store is normalized by the law's
 * analytic sd (the combined 9 x 9 kernel's energy over the innovations' variance), not by the realization's. A
 * coarse layer adds the X100VI's long periods, and each sample is quantized to the law's 16 Lloyd-Max levels. A pixel pair's two bins are one byte, b0 << 4 | b1.
 * With a white share f (ACROS's built-in grain beside LARGE) each sample is sqrt(1 - f) of the law plus sqrt(f) of an independent uniform innovation of the same sd
 * before it is quantized.
 *
 * Renewal. CPU0 builds the store when it is first needed, and again after a stopped core 1 has returned. After a
 * grained shot outside continuous drive core 1 rebuilds the whole store from that shot's seed, in place
 * (lib/core1-job). Every core-1 store job goes through store_job_submit and store_job_settle, and only one core
 * writes the store at a time: from submission until the job has returned it is core 1's. Before CPU0 or a lane
 * reads or writes it, store_job_settle cancels a job core 1 has not claimed (the store stays as it was, valid) and
 * waits for a claimed one while its step count moves, however long the job takes. A count that stands still for
 * STORE_STILL_TICKS is a fault: the job is abandoned and counted (x70_grain_store_faults), and the shot is not grained; the store
 * stays core 1's until the job has returned, and the first prepare after that rebuilds it on CPU0.
 *
 * Apply. The table is grain.c's: a byte per luma level selects a slot; a slot holds 256 pairs of
 * {positive, negative} deltas, 2 KiB. Store rows keep their first word again at the end, so FM_grainRegionRows
 * (grain_row.S) reads every region's row in place, cross-fading its first GRAIN_STORE_SEAM pixels with the left
 * neighbor's view continued; in a region's top seam rows x70_grain_row_seam also fades with the view above, which
 * each lane copies into its own line first.
 * Rows go region by region, not line by line: the next row's store bytes are then beside this row's in the cache, and
 * a region's setup is spent once for all its rows. The more rows a call gives, the less of both a row pays, so the
 * shot's walk asks for FM_GRAIN_STORE_TILE_ROWS (lib/still-passes/exr2/workers).
 *
 * Memory. Everything is one cached spare-memory buffer, held while LARGE is chosen: the store and its copy, core
 * 1's build rings (also CPU0's for the first build), the table, the seam blends and both lanes. It is registered
 * with lib/core1-caches so core 1 drops its copies when it claims a job, and released by FM_GrainStore_release,
 * once no abandoned job can still write it. */
#include "x70mod.h"
#include "x70_grain.h"
#include "grain_shared.h"
#include "x70_spare_memory.h"
#include "x70_core1_caches.h"
#include "fm_core1_hand_back.h"
#include "fm_caches.h"
#include "fm_core_jobs.h"

#define STORE 256u
#define STORE_GROUPS (STORE / 2u)
#define STRIDE (STORE_GROUPS + 4u)          /* a stored row and its first word again, so no quad read wraps */
#define STORE_MASK (STORE - 1u)
#define REGION 128u                        /* pixels, square */
#define REGION_GROUPS (REGION / 2u)
#include "store_seam.h"
#define SEAM (GRAIN_STORE_SEAM + 0u)              /* cross-faded columns and rows at each region's left and top */
#define SEAM_GROUPS (SEAM / 2u)
#define MAX_REGIONS ((GRAIN_MAX_GROUPS + REGION_GROUPS - 1u) / REGION_GROUPS)
#define BINS 16u
#define PAIRS (BINS * BINS)
#define SLOTS 8u                           /* the level map in slot 0's first 256 bytes, then up to 7 slots */
#define FINE 128u                          /* quantize's steps over +-4 sd */
#define REACH 4u                           /* store row r depends on innovation rows r - 4 .. r + 4 */

#define PAD 2                              /* each ring row repeats two samples of the other end */
#define ROW (STORE + 2u * PAD)
#define W0 GRAIN_X100VI_SHAPE_W0
#define W1 GRAIN_X100VI_SHAPE_W1
#define W2 GRAIN_X100VI_SHAPE_W2
#define W3 GRAIN_X100VI_SHAPE_W3
#define W4 GRAIN_X100VI_SHAPE_W4
#define W5 GRAIN_X100VI_SHAPE_W5
/* The build's loops: eight row streams each, so the frame pointer's register is needed for data. */
#define BUILD_LOOP __attribute__((noinline, optimize("omit-frame-pointer")))

/* The build's rows, each wrapped by PAD so no inner loop wraps an index. */
struct grain_rings {
    short u[5][ROW];                       /* five rows of innovations */
    int r[3][ROW];                         /* the shape's column sums for the center, +-1 and +-2 columns */
    int s[ROW];                            /* one shaped row */
    int h[5][STORE];                       /* five shaped, row-filtered rows */
};

/* A region's view of the store: row `row` of `base` at its local row 0, `step` rows on per local row (1 or
 * STORE_MASK, which is -1), and group `col` at its local group 0. */
struct store_view {
    const unsigned char *base;
    unsigned int row, step, col;
};

/* One region's rows for FM_grainRegionRows (grain_row.S reads both structures by offset). A row is a quad cross-faded
 * with the left neighbor, then `before` quads, then `after` more from 128 bytes back. */
struct grain_region {                      /* fixed for the band row */
    int own_step, left_step;               /* bytes to the next plane row's store row */
    int at;                                /* from the region's first group to the first one after the head quad */
    int middle, end;                       /* to the groups about 31 and 62 on, preloaded a row ahead */
    unsigned int quads;                    /* before | after << 8 */
};
struct grain_walk {
    const unsigned char *own, *left;       /* the region's first group, and the left neighbor's continuation */
    unsigned int rows, advance;            /* bytes from a row's end to the next row's start */
    unsigned int next, last_next;          /* bytes ahead to preload the plane: the row below; in the last row, the
                                            * first row of the region to the right. No store row wraps in a walk. */
    const unsigned char *seam;
};

/* Each core composes in its own lane; whole cache lines, so the cores never share one. views[0] are the regions of
 * band row `band` from index 0, the left neighbor of the first region, and views[1] those of the band row above. */
struct store_lane {
    unsigned char line[REGION_GROUPS];
    unsigned char above[REGION_GROUPS];
    struct store_view views[2][MAX_REGIONS + 1u];
    struct grain_region fixed[MAX_REGIONS];
    unsigned int band, seed, regions, valid;
} __attribute__((aligned(32)));

struct grain_store {
    /* Core 1's while a renewal is pending: written by the job, then cleaned to memory. */
    unsigned char s[STORE * STRIDE];
    unsigned char t[STORE * STRIDE];     /* t[x][y / 2] holds s's samples (y, x) and (y + 1, x) */
    struct grain_rings rings;
    /* CPU0's, read by both lanes. */
    unsigned int table[SLOTS * PAIRS * 2u] __attribute__((aligned(32)));
    unsigned char seam[SEAM][PAIRS];           /* [l][neighbor << 4 | own]: the bin of a cross-fade at column l */
    struct store_lane lanes[2];
} __attribute__((aligned(32)));

/* GRAIN EFFECT's store, SMALL or LARGE: one buffer, held while GRAIN EFFECT is on. */
FM_MEMORY_PLAN(store_plan, "grain/store", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "grain-effect=ON",
               FM_PLAN_CACHED, sizeof(struct grain_store), 32, 1);

/* What core 1 reads, by value: CPU0's own copies of its pointers may not have reached memory. */
/* A build's kernel: three taps along rows, three down columns, GRAIN_STORE_* flags, then the white share of its
 * variance (Q15). */
#define KERNEL 8u
#define FLAGS 6u
#define WHITE 7u
struct store_job {
    unsigned int nonce, seed;
    struct grain_store *store;
    short kernel[KERNEL];
};
X70_SHARED struct FM_CoreJob x70_grain_store_core1;
/* A store job's step count standing still this long (10 ms ticks; 90 to 100 ms, by where the first tick falls) is
 * a fault. A false one costs a shot its grain, so it is far longer than any stretch between steps under load:
 * - The longest stretch is 97,232 instructions, from a plane's last row through the second plane's first; rows are
 *   20,377 or 32,401, the first step comes 58,194 after entry and the return 39,072 after the last
 *   (tests/test_store.py's renewal, 16.88 M instructions in all).
 * - Emulated, a store build runs at about 3.6 ns an instruction: a rebuild of the 8.6 M-instruction store of one
 *   plane and its transposed copy added about 31 ms to a shot's pass in the X-E2S and X70 emulator walkthroughs
 *   (film-grain/walkthroughs/auto.py, 186.9 and 188.9 ms; the emulator's declared instruction rate, not a camera
 *   measurement). The longest stretch is 0.35 ms emulated, the whole renewal about 61 ms.
 * - The camera: no X70 or X-E2S clock is measured, and a memory-bound loop ran seven times slower on the camera
 *   than emulated. Taken as
 *   the bound: the longest stretch 2.5 ms, the whole renewal about 430 ms.
 * - Load: core 1's stock work runs in priority-2 execution workers, the store job's own priority,
 *   so it can share core 1 but not preempt the job: at
 *   most twice as long, 4.9 ms. The job's cache maintenance, about 2,500 lines of the store and its rings before
 *   done, adds about 2.5 ms at a microsecond a line, and interrupts on core 1 microseconds.
 * So the budget is at least 11 times the stretch with every factor stacked, and about 260 times the emulated one.
 * A renewal itself may outlast it: only the step count's stillness is a fault. A shot whose prepare finds a
 * claimed renewal waits for it, at most the rest of the renewal: about 430 ms at the bound above, 860 ms should
 * core 1 share time with stock work all the while. The shot is still grained; it is only delayed. */
#define STORE_STILL_TICKS 10u
/* Store jobs core 1 stopped in, and stores the plan did not place, for the bug report. */
X70_SHARED unsigned int x70_grain_store_faults;

typedef void store_row_fn(unsigned int *line, unsigned int groups, const unsigned char *noise,
                          const unsigned int *table);
store_row_fn x70_grain_row_store, x70_grain_row_store_nopld;
static store_row_fn *const store_paths[X70_GRAIN_PATHS] = {x70_grain_row_store, x70_grain_row_store_nopld};

/* Exported: the store stays held while LARGE is chosen, and tools tell it from a leak by this name. */
struct grain_store *grain_store_buffer FM_CROSS_CORE;
static unsigned int layout_seed FM_CROSS_CORE;
/* Core 1's rows read the store's place and its layout's seed (decomp/mods/CROSS_CORE.md): each owns whole cache
 * lines, and FM_GrainStore_clean writes them back after every write, before the row stage reads them. */
FM_CORE1_INPUT(grain_store_buffer, FM_GrainStore_clean);
FM_CORE1_INPUT(layout_seed, FM_GrainStore_clean);
static unsigned int built, orphaned, table_strength;
static short built_kernel[KERNEL];
static unsigned int shot_seed;             /* the last grained shot's seed, until its renewal is submitted */
static unsigned int pending;               /* the submitted store job's nonce */
static short pending_white, next_white;    /* the share it builds, and the one the next renewal will */
static const unsigned short *table_amplitude;

static unsigned int mix(unsigned int a, unsigned int b)
{
    unsigned int x = a * 2654435761u ^ b * 2246822519u;
    x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
    return x | 1u;
}

static unsigned int hash3(unsigned int a, unsigned int b, unsigned int c)
{
    unsigned int x = a * 2654435761u ^ b * 2246822519u ^ c * 3266489917u;
    x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
    return x;
}

/* One row's innovations, 2b - 255 for uniform bytes b (variance (256^2 - 1) / 3), at u[0 .. STORE), wrapped. */
static void BUILD_LOOP innovations(short *u, unsigned int state)
{
    unsigned int x, i;
    for (x = 0; x < STORE; x += 4) {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        for (i = 0; i < 4; ++i)
            u[x + i] = (short)((int)(state >> (8 * i) & 255u) * 2 - 255);
    }
    u[-2] = u[STORE - 2]; u[-1] = u[STORE - 1]; u[STORE] = u[0]; u[STORE + 1] = u[1];
}

/* The shape over rows r - 2 .. r + 2, summed down each column first, one sum per column distance:
 * r0 = W0 c + W1 a + W3 b at the center, r1 = W1 c + W2 a + W4 b at +-1 and r2 = W3 c + W4 a + W5 b at +-2,
 * with c row r, a rows r +- 1 and b rows r +- 2 summed. */
static void BUILD_LOOP column_sums(int *r0, int *r1, int *r2, const short *u0, const short *u1,
                                                  const short *c, const short *u3, const short *u4)
{
    int x;
    for (x = -PAD; x < (int)STORE + PAD; ++x) {
        int cx = c[x], a = u1[x] + u3[x], b = u0[x] + u4[x];
        r0[x] = W0 * cx + W1 * a + W3 * b;
        r1[x] = W1 * cx + W2 * a + W4 * b;
        r2[x] = W3 * cx + W4 * a + W5 * b;
    }
}

/* Without the shape (50 mm): the innovations alone, in column_sums' Q8. */
static void BUILD_LOOP unshaped(int *r0, int *r1, int *r2, const short *c)
{
    int x;
    for (x = -PAD; x < (int)STORE + PAD; ++x) {
        r0[x] = c[x] << 8;
        r1[x] = r2[x] = 0;
    }
}

/* The shaped row (Q8 shift), wrapped, then the kernel along it, circular in x. */
static void BUILD_LOOP row_filter(int *out, int *s, const int *r0, const int *r1, const int *r2, int k0, int k1,
                                  int k2)
{
    int x;
    for (x = 0; x < (int)STORE; ++x)
        s[x] = (r0[x] + r1[x - 1] + r1[x + 1] + r2[x - 2] + r2[x + 2]) >> 8;
    s[-2] = s[STORE - 2]; s[-1] = s[STORE - 1]; s[STORE] = s[0]; s[STORE + 1] = s[1];
    for (x = 0; x < (int)STORE; ++x)
        out[x] = k0 * s[x] + k1 * (s[x - 1] + s[x + 1]) + k2 * (s[x - 2] + s[x + 2]);
}

static unsigned long long isqrt64(unsigned long long value)
{
    unsigned long long bit = 1ull << 62, result = 0;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= result + bit) { value -= result + bit; result = (result >> 1) + bit; }
        else result >>= 1;
        bit >>= 2;
    }
    return result;
}

/* The law's sd of a column-filtered sample (Q8 shape over the kernel's row and column taps): the innovations'
 * variance times the energy of the combined 9 x 9 kernel, the shape's taps convolved with the kernel's. */
static unsigned int law_sd(const short *kernel)
{
    static const short shapes[2][6] = {{256, 0, 0, 0, 0, 0}, {W0, W1, W2, W3, W4, W5}};
    const short *shape = shapes[(kernel[FLAGS] & GRAIN_STORE_SHAPED) != 0];
    static const unsigned char tap[5][5] = {{5, 4, 3, 4, 5}, {4, 2, 1, 2, 4}, {3, 1, 0, 1, 3},
                                            {4, 2, 1, 2, 4}, {5, 4, 3, 4, 5}};
    const int k5[5] = {kernel[2], kernel[1], kernel[0], kernel[1], kernel[2]};
    const int c5[5] = {kernel[5], kernel[4], kernel[3], kernel[4], kernel[5]};
    unsigned long long energy = 0;
    int y, x, dy, dx;
    for (y = 0; y < 9; ++y)
        for (x = 0; x < 9; ++x) {
            long long c = 0;
            for (dy = 0; dy < 5; ++dy)
                for (dx = 0; dx < 5; ++dx) {
                    int ky = y - dy, kx = x - dx;
                    if (ky >= 0 && ky < 5 && kx >= 0 && kx < 5)
                        c += (long long)shape[tap[dy][dx]] * c5[ky] * k5[kx];
                }
            c >>= 8;               /* the shaped row's >> 8 */
            energy += (unsigned long long)(c * c);
        }
    return (unsigned int)isqrt64(energy * 21845u);     /* (256^2 - 1) / 3 */
}

/* The bins' levels, sd in Q8. The bins split the law's distribution (kurtosis 2.78) at the midpoints of its
 * Lloyd-Max levels -650, -501, -396, -310, -234, -163, -97, -32 and their mirror; each level is the mean of a normal
 * distribution over the bin's probability, scaled to the same 0.996 of the law's sd. The X100VI's JPEGs measure
 * kurtosis 2.9: Lloyd-Max levels gave ours 2.7, which with the same sd reads heavier (more mid-amplitude grain, fewer
 * clean pixels); these give 2.89. bins[f]: the bin of step f of FINE over +-4 sd. */
static const short levels_q8[BINS] = {-678, -508, -395, -306, -228, -159, -94, -31, 31, 94, 159, 228, 306, 395, 508, 678};
static const unsigned char bins[FINE] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1,
    1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7,
    8, 8, 8, 8, 9, 9, 9, 9, 10, 10, 10, 10, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 13, 13, 13, 13, 13, 13, 14, 14, 14, 14,
    14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15};

/* Bin of a column-filtered sample: scale_q20 steps of FINE per 256 units, saturated, then bins. */
static inline unsigned int quantize(int v, int scale_q20)
{
    int b = ((v >> 8) * scale_q20 + (int)(FINE / 2u << 20)) >> 20;
#ifdef __arm__
    unsigned int q;
    __asm__("usat %0, #7, %1" : "=r"(q) : "r"(b));
    return bins[q];
#else
    return bins[b < 0 ? 0 : b > (int)FINE - 1 ? FINE - 1u : (unsigned int)b];
#endif
}

/* The coarse layer: an 8 x 8 torus of uniform values, one cell COARSE px, bilinear between cell centers and added
 * to every sample before quantization. The X100VI holds more power at periods above 30 px than the five-tap law
 * (0.070 of the 0.01-0.29 cyc/px band at its lowest bin against the store's 0.041); a layer of sd about 0.06 of the
 * law's restores 0.064 without changing lag 1 or 2. It costs one grid row (8 hashes) and a multiply-add a sample. */
#define COARSE 32u
#define CELLS (STORE / COARSE)
static void coarse_row(int *c, unsigned int seed, unsigned int y, unsigned int law)
{
    /* Cell values law * 0.2208 * (u / 32768), u uniform over +-32768: 0.085 times the bilinear layer's 2.6 per sd. */
    const unsigned int i0 = y / COARSE, i1 = (i0 + 1u) % CELLS;
    const int wy = (int)(2u * (y % COARSE) + 1u);           /* of 2 * COARSE, at pixel centers */
    int g[CELLS + 1];
    unsigned int j, x;
    for (j = 0; j < CELLS; ++j) {
        long long u0 = (long long)(mix(seed ^ 0x9e3779b9u, i0 * CELLS + j) >> 16) - 32768;
        long long u1 = (long long)(mix(seed ^ 0x9e3779b9u, i1 * CELLS + j) >> 16) - 32768;
        long long v = (u0 * (int)(2u * COARSE - (unsigned int)wy) + u1 * wy) * law;
        g[j] = (int)((v * 7235) >> 36);                     /* 0.2208 / (32768 * 64) in Q36 */
    }
    g[CELLS] = g[0];
    for (x = 0; x < STORE; ++x) {
        const int wx = (int)(2u * (x % COARSE) + 1u);
        j = x / COARSE;
        c[x] = (g[j] * (int)(2u * COARSE - (unsigned int)wx) + g[j + 1u] * wx) >> 6;
    }
}

/* One store row from shaped rows r - 2 .. r + 2: the kernel down each column, plus the coarse layer c,
 * quantized, two bins a byte. */
static void BUILD_LOOP column_filter(unsigned char *out, const int *h0, const int *h1, const int *h2,
                                                    const int *h3, const int *h4, int k0, int k1, int k2,
                                                    int scale_q20, const int *c)
{
    unsigned int x;
    for (x = 0; x < STORE; x += 2) {
        int v0 = k0 * h2[x] + k1 * (h1[x] + h3[x]) + k2 * (h0[x] + h4[x]) + c[x];
        int v1 = k0 * h2[x + 1] + k1 * (h1[x + 1] + h3[x + 1]) + k2 * (h0[x + 1] + h4[x + 1]) + c[x + 1];
        out[x / 2] = (unsigned char)(quantize(v0, scale_q20) << 4 | quantize(v1, scale_q20));
    }
}

/* Bin of a mixed sample (>> 8 already), as quantize. */
static inline unsigned int quantize_mixed(int x, int scale_q20)
{
    return quantize(x << 8, scale_q20);
}

/* column_filter's row, each sample (law * law_q15 + w * white_q15) >> 15 for an independent uniform innovation w
 * from `state`. */
static void BUILD_LOOP column_filter_white(unsigned char *out, int *const h[5], const short *taps, int scale_q20,
                                           const int *c, int law_q15, int white_q15, unsigned int state)
{
    const int k0 = taps[0], k1 = taps[1], k2 = taps[2];
    const int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3], *h4 = h[4];
    unsigned int x, i, w = 0;
    for (x = 0; x < STORE; x += 2) {
        unsigned int pair = 0;
        if (!(x & 3u)) {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            w = state;
        }
        for (i = x; i < x + 2u; ++i) {
            int v = k0 * h2[i] + k1 * (h1[i] + h3[i]) + k2 * (h0[i] + h4[i]) + c[i];
            v = ((v >> 8) * law_q15 + ((int)(w & 255u) * 2 - 255) * white_q15) >> 15;
            w >>= 8;
            pair = pair << 4 | quantize_mixed(v, scale_q20);
        }
        out[x / 2] = (unsigned char)pair;
    }
}

/* One 256 x 256 plane of the law from `seed`, circular in both axes. */
/* nonce: core 1's job, which counts each row as a step; 0 on CPU0. */
static void fill(unsigned char *plane, unsigned int seed, const short *kernel, struct grain_rings *rings,
                 unsigned int nonce)
{
    const int k0 = kernel[0], k1 = kernel[1], k2 = kernel[2], c0 = kernel[3], c1 = kernel[4], c2 = kernel[5];
    const unsigned int law = law_sd(kernel);
    const unsigned int coarse = kernel[FLAGS] & GRAIN_STORE_COARSE;
    /* With the coarse layer, its 0.4 % of the law's sd. */
    const unsigned int sd = (law + (coarse ? law >> 8 : 0u)) >> 8;
    const int scale_q20 = (int)((FINE << 20) / (8u * sd));
    /* sqrt(1 - f) in Q15, and sqrt(f) times the law's sd over the innovations' (1774 / 2^18 = 1 / 147.8). */
    const unsigned int white = (unsigned int)kernel[WHITE];
    const int law_q15 = white ? (int)isqrt64((unsigned long long)(32768u - white) << 15) : 0;
    const int white_q15 = white ? (int)(((unsigned int)isqrt64((unsigned long long)white << 15) * sd >> 8) * 1774u >> 10)
                                : 0;
    const unsigned int base = STORE - REACH;
    unsigned int t, d;
    /* Rows are numbered t from innovation row -4; ring slot t % 5. Shaped row t - 4 needs innovations t - 2 ..
     * t + 2, and store row t - 6 needs shaped rows t - 8 .. t - 4. */
    for (t = 0; t < 4; ++t)
        innovations(rings->u[t % 5u] + PAD, mix(seed, (base + t) & STORE_MASK));
    for (t = 2; t < STORE + 6u; ++t) {
        short *u[5];
        int *r0 = rings->r[0] + PAD, *r1 = rings->r[1] + PAD, *r2 = rings->r[2] + PAD;
        if (nonce)
            FM_CoreJobs_step(&x70_grain_store_core1, nonce);
        innovations(rings->u[(t + 2u) % 5u] + PAD, mix(seed, (base + t + 2u) & STORE_MASK));
        for (d = 0; d < 5; ++d)
            u[d] = rings->u[(t - 2u + d) % 5u] + PAD;
        if (kernel[FLAGS] & GRAIN_STORE_SHAPED)
            column_sums(r0, r1, r2, u[0], u[1], u[2], u[3], u[4]);
        else
            unshaped(r0, r1, r2, u[2]);
        row_filter(rings->h[t % 5u], rings->s + PAD, r0, r1, r2, k0, k1, k2);
        if (t < 6)
            continue;
        if (coarse)
            coarse_row(rings->s + PAD, seed, t - 6u, law);
        else
            for (d = 0; d < STORE; ++d)
                rings->s[PAD + d] = 0;
        if (white) {
            int *const h[5] = {rings->h[(t - 4u) % 5u], rings->h[(t - 3u) % 5u], rings->h[(t - 2u) % 5u],
                               rings->h[(t - 1u) % 5u], rings->h[t % 5u]};
            column_filter_white(plane + (t - 6u) * STRIDE, h, kernel + 3, scale_q20, rings->s + PAD, law_q15, white_q15,
                                mix(seed ^ 0x6a09e667u, t - 6u));
        } else {
            column_filter(plane + (t - 6u) * STRIDE, rings->h[(t - 4u) % 5u], rings->h[(t - 3u) % 5u],
                          rings->h[(t - 2u) % 5u], rings->h[(t - 1u) % 5u], rings->h[t % 5u], c0, c1, c2, scale_q20,
                          rings->s + PAD);
        }
    }
    for (t = 0; t < STORE; ++t)
        for (d = 0; d < 4u; ++d)
            plane[t * STRIDE + STORE_GROUPS + d] = plane[t * STRIDE + d];
}

/* The store's two planes, independent realizations from `seed`: twice the content a region can read, so the plane
 * repeats half as often as from one plane and its transposed copy, and no view turns rows into columns. */
static void build(struct grain_store *store, unsigned int seed, const short *kernel, struct grain_rings *rings,
                  unsigned int nonce)
{
    fill(store->s, seed, kernel, rings, nonce);
    fill(store->t, seed ^ 0x9e3779b9u, kernel, rings, nonce);
}

/* Core 1: the store and its copy, rebuilt in place from the shot's seed. */
unsigned int x70_grain_store_core1_job(unsigned int payload, unsigned char length)
{
    const struct store_job *job = (const struct store_job *)payload;
    struct grain_store *store;
    if (length != sizeof *job || !FM_CoreJobs_claim(&x70_grain_store_core1, job->nonce))
        return 0;
    FM_Core1Caches_drop();
    store = job->store;
    build(store, job->seed, job->kernel, &store->rings, job->nonce);
    /* The drop covers the whole registered store, the rings too: none of this core's lines of it may reach memory
     * after it is released. */
    FM_Core1Caches_finish(&x70_grain_store_core1, job->nonce);
    return 0;
}

/* The only way a core-1 store job is submitted: the built kernel's store with white share `white`, from `seed`.
 * Returns 1 when core 1 has it. */
static int store_job_submit(unsigned int seed, short white)
{
    struct store_job payload, *job = &payload;
    unsigned int i;
    job->seed = seed;
    job->store = grain_store_buffer;
    for (i = 0; i < KERNEL; ++i)
        job->kernel[i] = built_kernel[i];
    job->kernel[WHITE] = pending_white = white;
    pending = FM_CoreJobs_submit(&x70_grain_store_core1, x70_grain_store_core1_job, job, sizeof *job);
    return pending != 0;
}

/* The only way CPU0 takes the store back from a store job: 1 when no job can write it any more (the pending one
 * returned, or was canceled before core 1 claimed it); 0 while a stopped job may still write it. */
static int store_job_settle(void)
{
    int ran;
    unsigned int nonce = pending;
    if (nonce) {
        ran = FM_CoreJobs_joinMoving(&x70_grain_store_core1, nonce, STORE_STILL_TICKS);
        pending = 0;
        if (ran < 0) {
            /* Rebuilt on CPU0 once the job has returned: what it left is not trusted. */
            built = 0;
            ++x70_grain_store_faults;
            return 0;
        }
        if (ran) {
            FM_Caches_transfer(grain_store_buffer, __builtin_offsetof(struct grain_store, rings), FM_CACHES_INVALIDATE,
                               FM_CACHES_NONE);
            built_kernel[WHITE] = pending_white;
        }
    }
    return !FM_CoreJobs_quarantined(&x70_grain_store_core1);
}

/* After a grained shot outside continuous drive: core 1 renews the store from that shot's seed. Without a free
 * worker slot the store stays as it is. */
void FM_GrainStore_renew(void)
{
    const unsigned int seed = shot_seed;
    if (!seed || pending || !built || orphaned || FM_CoreJobs_quarantined(&x70_grain_store_core1))
        return;
    shot_seed = 0;
    (void)store_job_submit(seed, next_white);
}

/* When a still's development starts: core 1 builds white's share into the store, from a new seed, unless the store
 * has it or a job is building it. Never waits: before the last shot's renewal, or while core 1 is building, it only
 * sets the share a renewal takes, and the shot's prepare builds what is missing. Returns 1 when core 1 was asked. */
int FM_GrainStore_want(unsigned int white)
{
    if (!built || orphaned || FM_CoreJobs_quarantined(&x70_grain_store_core1))
        return 0;
    next_white = (short)white;
    if (shot_seed || (pending && (pending_white == (short)white ||
                                  !FM_CoreJobs_wait(&x70_grain_store_core1, pending, 0) || !store_job_settle())))
        return 0;
    if (built_kernel[WHITE] == (short)white)
        return 0;
    return store_job_submit(mix(layout_seed ^ white, 0x5be0cd19u), (short)white);
}

int FM_GrainStore_stopped(void)
{
    return FM_CoreJobs_quarantined(&x70_grain_store_core1);
}

/* |product| >> 20 with product's sign, dithered: offset (0 .. 15) adds (offset + 0.5) / 16 of a step before the
 * floor, so a delta rounds up or down by where its partner's bin falls rather than to nearest. Over a plane the
 * deltas' mean magnitude and sd then follow the strength continuously; rounding to nearest gave small strengths
 * (AUTO's) identical tables across whole ranges. */
static int store_delta(int product, unsigned int offset)
{
    unsigned int magnitude = (unsigned int)(product < 0 ? -product : product);
    int delta = (int)((magnitude + ((offset * 2u + 1u) << 15)) >> 20);
    return product < 0 ? -delta : delta;
}

static unsigned int clamp_byte(int delta)
{
    return (unsigned int)(delta > 255 ? 255 : delta);
}

/* Slot 0's first 256 bytes map luma levels to slots: level l's slot's byte offset in the table in the halfword at
 * byte 16 l, so a group's luma byte & 0xf0 indexes it. Levels with the same deltas share one, so a size needs at
 * most a slot for each distinct amplitude it lists: tools/film_grain/test_film_grain_tools.py checks every size's
 * amplitudes fit the SLOTS - 1 there are, so no strength can run out of them. */
static void store_table(unsigned int strength, const unsigned short *amplitude)
{
    unsigned int *table = grain_store_buffer->table;
    unsigned short *map = (unsigned short *)table;
    unsigned int level, slots = 1, slot, q0, q1, i, words = PAIRS * 2u;
    for (level = 0; level < GRAIN_LEVELS; ++level) {
        int a = (int)(strength * amplitude[level]);
        unsigned int *fresh = &table[slots * words];
        for (q0 = 0; q0 < BINS; ++q0)
            for (q1 = 0; q1 < BINS; ++q1) {
                /* Each delta's offset from its own bin and its partner's: 7 is coprime with 16, so each own bin
                 * has its own offset when the pair agrees, as neighbors mostly do (lag 1 about 0.75). */
                int d0 = store_delta(levels_q8[q0] * a, (q0 * 7u + q1 * 4u + 3u) & 15u);
                int d1 = store_delta(levels_q8[q1] * a, (q1 * 7u + q0 * 4u + 3u) & 15u);
                unsigned int *entry = &fresh[(q0 * BINS + q1) * 2u];
                entry[0] = (d0 > 0 ? clamp_byte(d0) : 0u) | (d1 > 0 ? clamp_byte(d1) : 0u) << 8;
                entry[1] = (d0 < 0 ? clamp_byte(-d0) : 0u) | (d1 < 0 ? clamp_byte(-d1) : 0u) << 8;
            }
        for (slot = 1; slot < slots; ++slot) {
            const unsigned int *kept = &table[slot * words];
            for (i = 0; i < words && kept[i] == fresh[i]; ++i)
                ;
            if (i == words)
                break;
        }
        map[level * 8u] = (unsigned short)(slot * PAIRS * 8u);
        if (slot == slots)
            ++slots;
    }
}

/* seam[l][a << 4 | b]: bins a (the neighbor's view) and b (the region's own) cross-faded at seam column or row l,
 * cos and sin of pi / 2 (l + 0.5) / SEAM (Q15), requantized to the nearest of the 16 levels. */
static void seam_blends(unsigned char (*seam)[PAIRS])
{
#if SEAM == 8
    static const unsigned short cosine_q15[SEAM] = {32610, 31357, 28899, 25330, 20788, 15447, 9512, 3212};
#elif SEAM == 4
    static const unsigned short cosine_q15[SEAM] = {32138, 27246, 18205, 6393};
#elif SEAM == 2
    static const unsigned short cosine_q15[SEAM] = {30274, 12540};
#else
    static const unsigned short cosine_q15[1] = {0};
#endif
    unsigned int l, a, b;
    for (l = 0; l < SEAM; ++l)
        for (a = 0; a < BINS; ++a)
            for (b = 0; b < BINS; ++b) {
                /* The blend in sd Q8, then its step of FINE (16 a step) from -4 sd. */
                int v = (int)cosine_q15[l] * levels_q8[a] + (int)cosine_q15[SEAM - 1u - l] * levels_q8[b];
                int f = ((v >> 15) + 1024) >> 4;
                seam[l][a << 4 | b] = bins[f < 0 ? 0 : f > (int)FINE - 1 ? FINE - 1u : (unsigned int)f];
            }
}

static void release_buffer(void)
{
    /* The planned reserve registered the store with core 1's caches, and the release unregisters it. */
    x70_spare_memory_release(grain_store_buffer);
    grain_store_buffer = 0;
    FM_Caches_transfer(&grain_store_buffer, FM_CROSS_CORE_LINE, FM_CACHES_CLEAN, FM_CACHES_NONE);
    built = orphaned = 0;
    table_strength = 0;
}

int FM_GrainStore_prepare(unsigned int seed, unsigned int strength, const unsigned short *amplitude,
                          const short *rows, const short *columns, unsigned int flags, unsigned int white)
{
    const short kernel[KERNEL] = {rows[0], rows[1], rows[2], columns[0], columns[1], columns[2], (short)flags,
                                  (short)white};
    unsigned int i, same;
    struct grain_store *store = grain_store_buffer;
    if (orphaned) {
        /* Released while a stalled renewal could still write it: ours again once the job has returned. */
        if (FM_CoreJobs_quarantined(&x70_grain_store_core1))
            return 0;
        release_buffer();
        store = 0;
    }
    if (!store) {
        /* The build places the store (store_plan), and the reserve registers it with core 1's caches: only a
         * wrong declaration can leave it unplaced, and that is a fault, counted with core 1's. */
        store = grain_store_buffer = FM_PLAN_RESERVE(store_plan, sizeof *store);
        if (!store) {
            ++x70_grain_store_faults;
            return 0;
        }
        seam_blends(store->seam);
        built = table_strength = 0;
    }
    if (!store_job_settle())
        return 0;
    next_white = (short)white;
    for (i = 0, same = built; i < KERNEL; ++i)
        same &= built_kernel[i] == kernel[i];
    if (!same) {
        build(store, seed, kernel, &store->rings, 0);
        /* Core 1 writes these in place next: none of CPU0's lines of them may reach memory later. */
        FM_Caches_transfer(store, __builtin_offsetof(struct grain_store, table), FM_CACHES_CLEAN_INVALIDATE,
                           FM_CACHES_NONE);
        for (i = 0; i < KERNEL; ++i)
            built_kernel[i] = kernel[i];
        built = 1;
    }
    /* Seed 0 is a settings prebuild, not a shot: it spends no renewal. */
    shot_seed = seed;
    layout_seed = seed;
    if (table_strength != strength + 1u || table_amplitude != amplitude) {
        store_table(strength, amplitude);
        table_strength = strength + 1u;
        table_amplitude = amplitude;
    }
    FM_GrainStore_clean();   /* core 1's rows read what this shot set */
    return 1;
}

/* What core 1's rows read that CPU0 writes: the store's place, the layout's seed, the table and the seam blends. */
__attribute__((noinline)) void FM_GrainStore_clean(void)
{
    FM_Caches_transfer(&grain_store_buffer, FM_CROSS_CORE_LINE, FM_CACHES_CLEAN, FM_CACHES_NONE);
    FM_Caches_transfer(&layout_seed, FM_CROSS_CORE_LINE, FM_CACHES_CLEAN, FM_CACHES_NONE);
    if (grain_store_buffer)
        FM_Caches_transfer(grain_store_buffer->table,
                           __builtin_offsetof(struct grain_store, lanes) - __builtin_offsetof(struct grain_store, table),
                           FM_CACHES_CLEAN, FM_CACHES_NONE);
}

void FM_GrainStore_release(void)
{
    const int settled = store_job_settle();
    shot_seed = 0;
    if (!grain_store_buffer)
        return;
    /* A stopped job may still write the buffer; it stays until the job has returned. */
    if (!settled) {
        orphaned = 1;
        return;
    }
    release_buffer();
}

/* Region (j - 1, i - 1)'s view (j and i count from the left and upper neighbors of the first region): a hashed
 * plane, offset into it, and upright or upside down. Offsets along a row are whole groups (even columns), as the
 * pairs are stored. */
static void region_view(struct store_view *view, const struct grain_store *store, unsigned int seed, unsigned int j,
                        unsigned int i)
{
    unsigned int h = hash3(seed, j, i), orientation = hash3(seed ^ 0x5bd1e995u, j, i) & 3u;
    unsigned int x = h & STORE_MASK, y = h >> 16 & STORE_MASK;
    view->base = orientation < 2u ? store->s : store->t;
    view->row = y;
    view->col = x / 2u;
    view->step = orientation & 1u ? STORE_MASK : 1u;
}

/* The quads after a region's head quad until its store row wraps, of `quads`. */
static unsigned int quads_before(unsigned int at, unsigned int quads)
{
    unsigned int before = (STORE_GROUPS - at + 3u) / 4u;
    return before < quads ? before : quads;
}

static void fix_region(struct grain_region *region, const struct store_view *own, const struct store_view *left,
                       unsigned int quads)
{
    const int col = (int)own->col, wrap = STORE_GROUPS - 1;
    const unsigned int before = quads_before((unsigned int)(col + 4) & (STORE_GROUPS - 1u), quads - 1u);
    region->own_step = own->step == 1u ? (int)STRIDE : -(int)STRIDE;
    region->left_step = left->step == 1u ? (int)STRIDE : -(int)STRIDE;
    region->at = ((col + 4) & wrap) - col;
    region->middle = ((col + 31) & wrap) - col;
    region->end = ((col + 62) & wrap) - col;
    region->quads = before | (quads - 1u - before) << 8;
}

static void band_views(struct store_lane *lane, const struct grain_store *store, unsigned int seed,
                       unsigned int band, unsigned int regions)
{
    unsigned int j;
    if (lane->valid && lane->seed == seed && lane->regions == regions) {
        if (lane->band == band)
            return;
        if (lane->band + 1u == band) {
            for (j = 0; j <= regions; ++j)
                lane->views[1][j] = lane->views[0][j];
            goto own;
        }
    }
    for (j = 0; j <= regions; ++j)
        region_view(&lane->views[1][j], store, seed, j, band);
own:
    for (j = 0; j <= regions; ++j)
        region_view(&lane->views[0][j], store, seed, j, band + 1u);
    for (j = 0; j < regions; ++j)
        fix_region(&lane->fixed[j], &lane->views[0][j + 1u], &lane->views[0][j], REGION_GROUPS / 4u);
    lane->band = band;
    lane->seed = seed;
    lane->regions = regions;
    lane->valid = 1;
}

static const unsigned char *view_row(const struct store_view *view, unsigned int r)
{
    return view->base + ((view->row + view->step * r) & STORE_MASK) * STRIDE;
}

/* `words` words of a 128-byte circular store row from byte `at`, into word-aligned `out`. */
static void circular_copy(unsigned int *out, const unsigned char *row, unsigned int at, unsigned int words)
{
    const unsigned int *w = (const unsigned int *)row;
    unsigned int i = at >> 2, shift = (at & 3u) * 8u, q, low, high;
    if (!shift) {
        for (q = 0; q < words; ++q)
            out[q] = w[(i + q) & (STORE_GROUPS / 4u - 1u)];
        return;
    }
    low = w[i & (STORE_GROUPS / 4u - 1u)];
    for (q = 0; q < words; ++q) {
        high = w[(i + q + 1u) & (STORE_GROUPS / 4u - 1u)];
        out[q] = low >> shift | high << (32u - shift);
        low = high;
    }
}

/* Bins a (neighbor) and b (own) of two pixel pairs, cross-faded at seam positions l0 and l1. */
static unsigned int fade(const unsigned char (*seam)[PAIRS], unsigned int l0, unsigned int l1, unsigned int a,
                         unsigned int b)
{
    return (unsigned int)seam[l0][(a & 0xf0u) | b >> 4] << 4 | seam[l1][(a << 4 & 0xf0u) | (b & 15u)];
}

/* A region's row r of bin pairs: its own view's, the first SEAM_GROUPS cross-faded with the left neighbor's view
 * continued past its region. */
static void region_row(unsigned char *out, const unsigned char (*seam)[PAIRS], const struct store_view *own,
                       const struct store_view *left, unsigned int r)
{
    const unsigned char *o = view_row(own, r), *l = view_row(left, r);
    unsigned int g;
    circular_copy((unsigned int *)out, o, own->col, REGION_GROUPS / 4u);
    for (g = 0; g < SEAM_GROUPS; ++g)
        out[g] = (unsigned char)fade(seam, 2u * g, 2u * g + 1u, l[(left->col + REGION_GROUPS + g) & (STORE_GROUPS - 1u)],
                                     o[(own->col + g) & (STORE_GROUPS - 1u)]);
}

/* Byte-wise saturating add then subtract, as uqadd8 and uqsub8. */
static unsigned int store_add_sub(unsigned int data, unsigned int plus, unsigned int minus)
{
    unsigned int out = 0, b;
    for (b = 0; b < 32; b += 8) {
        int v = (int)(data >> b & 0xffu) + (int)(plus >> b & 0xffu);
        v = v > 255 ? 255 : v;
        v -= (int)(minus >> b & 0xffu);
        out |= (unsigned int)(v < 0 ? 0 : v) << b;
    }
    return out;
}

/* `groups` groups of the plane from `noise`: whole quads by the row routine, the last 1 to 3 in C. */
static void apply_pairs(unsigned int *line, unsigned int groups, const unsigned char *noise, unsigned int path)
{
    const unsigned int *table = grain_store_buffer->table;
    const unsigned char *map = (const unsigned char *)table;
    unsigned int whole = groups & ~3u, g;
    if (whole)
        store_paths[path < X70_GRAIN_PATHS ? path : 0u](line, whole, noise, table);
    for (g = whole; g < groups; ++g) {
        unsigned int data = line[g];
        const unsigned int *entry =
            (const unsigned int *)(map + *(const unsigned short *)(map + (data & 0xf0u)) + noise[g] * 8u);
        line[g] = store_add_sub(data, entry[0], entry[1]);
    }
}

/* Region j's bin pairs in plane row `row` of its band, into the lane's line; on the first SEAM rows cross-faded
 * with the region above continued past its region. */
static void compose_region(struct store_lane *lane, const struct grain_store *store, unsigned int j, unsigned int r)
{
    unsigned int g;
    region_row(lane->line, store->seam, &lane->views[0][j + 1u], &lane->views[0][j], r);
    if (r >= SEAM)
        return;
    region_row(lane->above, store->seam, &lane->views[1][j + 1u], &lane->views[1][j], r + REGION);
    for (g = 0; g < REGION_GROUPS; ++g)
        lane->line[g] = (unsigned char)fade(store->seam, r, r, lane->above[g], lane->line[g]);
}


#if SEAM != 4 && SEAM != 8
#error "FM_grainRegionRows and x70_grain_row_seam cross-fade 4- or 8-pixel seams"
#endif
_Static_assert(sizeof(void *) != 4 || (sizeof(struct grain_walk) == 28 && sizeof(struct grain_region) == 24),
               "grain_row.S copies 7 and 6 words");
void FM_grainRegionRows(unsigned int *line, const unsigned int *table, const struct grain_walk *walk,
                        const struct grain_region *region);
void x70_grain_row_seam(unsigned int *line, unsigned int quads, const unsigned char *noise, const unsigned int *table,
                        const unsigned char *above, const unsigned char *fade);

/* Seam row r of region j, `quads` quads wide: the head quad composed here, the rest by x70_grain_row_seam from the
 * region's own row in place and the region above's row copied to the lane, cross-faded through seam[r]. */
static __attribute__((noinline)) void seam_region(unsigned int *line, struct store_lane *lane, const struct grain_store *store, unsigned int j,
                        unsigned int r, unsigned int quads)
{
    const struct store_view *own = &lane->views[0][j + 1u], *left = &lane->views[0][j];
    const struct store_view *up = &lane->views[1][j + 1u], *upleft = &lane->views[1][j];
    const unsigned char *o = view_row(own, r), *l = view_row(left, r);
    const unsigned char *u = view_row(up, r + REGION), *ul = view_row(upleft, r + REGION);
    unsigned int at = (own->col + 4u) & (STORE_GROUPS - 1u), before = quads_before(at, quads - 1u), g;
    unsigned char head[4] __attribute__((aligned(4)));
    for (g = 0; g < 4u; ++g) {
        unsigned int b = o[(own->col + g) & (STORE_GROUPS - 1u)], a = u[(up->col + g) & (STORE_GROUPS - 1u)];
        if (g < SEAM_GROUPS) {
            b = fade(store->seam, 2u * g, 2u * g + 1u, l[(left->col + REGION_GROUPS + g) & (STORE_GROUPS - 1u)], b);
            a = fade(store->seam, 2u * g, 2u * g + 1u, ul[(upleft->col + REGION_GROUPS + g) & (STORE_GROUPS - 1u)], a);
        }
        head[g] = (unsigned char)fade(store->seam, r, r, a, b);
    }
    x70_grain_row_store(line, 4u, head, store->table);
    circular_copy((unsigned int *)lane->above, u, (up->col + 4u) & (STORE_GROUPS - 1u), REGION_GROUPS / 4u - 1u);
    if (before)
        x70_grain_row_seam(line + 4, before, o + at, store->table, lane->above, store->seam[r]);
    if (quads - 1u > before)
        x70_grain_row_seam(line + 4u + 4u * before, quads - 1u - before, o + at + 4u * before - STORE_GROUPS,
                           store->table, lane->above + 4u * before, store->seam[r]);
}

/* The view's store row at plane row r of the band; *rows no more than those until it wraps. */
static inline const unsigned char *view_rows(const struct store_view *view, unsigned int r, unsigned int *rows)
{
    const unsigned int at = (view->row + view->step * r) & STORE_MASK;
    const unsigned int left = view->step == 1u ? STORE - at : at + 1u;
    if (*rows > left)
        *rows = left;
    return view->base + at * STRIDE;
}

/* `count` rows of region j from its row r (past the seam rows), `quads` quads wide. */
static __attribute__((noinline)) void region_rows(unsigned char *line, unsigned int pitch, struct store_lane *lane,
                                                  const struct grain_store *store, unsigned int j, unsigned int r,
                                                  unsigned int count, unsigned int quads)
{
    const struct store_view *left = &lane->views[0][j], *own = left + 1;
    const struct grain_region *region = &lane->fixed[j];
    struct grain_region narrow;
    struct grain_walk walk;
    if (quads != REGION_GROUPS / 4u) {
        fix_region(&narrow, own, left, quads);
        region = &narrow;
    }
    walk.advance = pitch - quads * 16u;
    walk.seam = store->seam[0];
    do {
        unsigned int n = count;
        walk.own = view_rows(own, r, &n) + own->col;
        walk.left = view_rows(left, r, &n) + ((left->col + REGION_GROUPS) & (STORE_GROUPS - 1u));
        count -= n;
        r += n;
        walk.rows = n;
        /* Below the walk's last row comes the rest of the region, or the region to the right. */
        walk.last_next = count ? pitch : quads * 16u - (n - 1u) * pitch;
        walk.next = n > 1u ? pitch : walk.last_next;
        FM_grainRegionRows((unsigned int *)line, store->table, &walk, region);
        line += n * pitch;
    } while (count);
}

void FM_GrainStore_tile(unsigned int rows, unsigned int pitch, unsigned int width, unsigned int first,
                        unsigned int count, unsigned int left, unsigned int span, unsigned int path,
                        unsigned int lane)
{
    const struct grain_store *store = grain_store_buffer;
    struct store_lane *state = &grain_store_buffer->lanes[lane & 1u];
    const unsigned int groups = width / 2u, regions = (groups + REGION_GROUPS - 1u) / REGION_GROUPS;
    const unsigned int begin = left / 2u, end = begin + span / 2u;
    while (count) {
        unsigned int r = first % REGION, n = REGION - r < count ? REGION - r : count, at, next, q;
        band_views(state, store, layout_seed, first / REGION, regions);
        for (at = begin; at < end; at = next) {
            const unsigned int j = at / REGION_GROUPS, start = j * REGION_GROUPS;
            const unsigned int stop = groups - start < REGION_GROUPS ? groups : start + REGION_GROUPS;
            unsigned char *line = (unsigned char *)(rows + (at - begin) * 4u);
            next = stop < end ? stop : end;
            /* A whole region of whole quads. One a span cuts, or a picture edge cuts inside a quad, and the timing
             * variants' write paths compose each row first. */
            if (path == X70_GRAIN_PATH_CACHED && at == start && next == stop && !((stop - start) & 3u)) {
                const unsigned int quads = (stop - start) / 4u;
                for (q = 0; q < n && r + q < SEAM; ++q)
                    seam_region((unsigned int *)(line + q * pitch), state, store, j, r + q, quads);
                if (q < n)
                    region_rows(line + q * pitch, pitch, state, store, j, r + q, n - q, quads);
            } else {
                for (q = 0; q < n; ++q) {
                    compose_region(state, store, j, r + q);
                    apply_pairs((unsigned int *)(line + q * pitch), next - at, state->line + (at - start), path);
                }
            }
        }
        rows += n * pitch;
        first += n;
        count -= n;
    }
}
FM_CORE1_DISPATCH(apply_pairs);  /* store_paths */

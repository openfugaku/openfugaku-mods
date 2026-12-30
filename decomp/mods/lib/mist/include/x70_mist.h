#ifndef X70_MIST_H
#define X70_MIST_H
/* MIST FILTER: a diffusion filter (Black Pro-Mist, Pro-Mist, Warm Pro-Mist) on a packed Y0 Y1 Cb Cr raster,
 * in linear light. Camera-independent plain C: the caller owns the raster, the working memory, the cores
 * and the caches; no camera calls. The model is the host prototype's final one (tests/reference_mist.py,
 * mist-proto README "Firmware handoff"):
 *
 *   gate g   1/16 plane: clipped occupancy f = Box(F), g = 1 - s((f - .02) / .13), times 0 on (and one cell
 *            around) any 8-connected bright component (Y > knee) with max f >= .15 or area > .005 pw^2
 *   ring h   1/16 plane: the color of bright unclipped pixels (Y > .4, max < .95, weight Y^2) on a 5 x 5
 *            ring around each cell, and the same weighted by chroma^16 inside accepted white-clipped cores
 *   shoulder e = (Cg - 1) tanh((M(Y) - 1) g / (Cg - 1)) Y, M the inverse shoulder above the knee (x 256),
 *            dilated by r = 3 W / 1280 px; source S = I + a (Y h - I) + E h (a: the core's own recolouring)
 *   fields   G_i = Gaussian(S, sigma_i), near / mid / far
 *   combine  A = d I + sum w_i G_i, d = 1 - sum(w) / eta; C = A + b(Y) I max(Y - A_Y, 0) / Y (below the knee
 *            nothing loses light); C += shadow(Y) (veil mean(I) + lift); gain; gamma-space saturation
 *
 * Stages, each bounded (a caller may run them as separate steps):
 *  1. x70_mist_extract (cell rows): one pass over every fourth pixel row: per 16 x 16 cell the clipped and
 *     bright (Y > knee) counts and the base (the cell's mean linear RGB, every other sampled row), and the
 *     image's linear sums (the veil's mean).
 *  2. x70_mist_analyse: occupancy box, bright components, gate, core mask, and the region of cells an active
 *     cell (bright, gate > 0) reads its ring color from (cell plane only; little work without bright cells).
 *  3. x70_mist_source (cell rows, in order): only the region's cells are read again: ring statistics and the
 *     shoulder's energy (the extension, dilated), the ring color of each active cell and its cores' own
 *     recolouring. Nothing to read without active cells.
 *  4. x70_mist_blur (one plane of six per call): near and mid fields on the cell plane, far field on a
 *     half-resolution plane, their weighted sum (the extension's three are skipped without active cells).
 *  5. x70_mist_light: per cell the light the fields add (an encoded luma code and its color), and this
 *     shot's veil in the composite tables.
 *  6. x70_mist_composite (tile rows): every pixel through one 256 x 256 table, one pass.
 * At 4896 x 3264 the cells (306 x 204) are the prototype's 1/16 plane; its 1/8 near plane is approximated on
 * the cells and its 1/32 far plane is the half-resolution plane. Sigmas are fractions of the width. */

struct x70_mist_config {
    unsigned int reduction;          /* cell size in pixels, even, 2..64 (set per shot by the caller) */
    unsigned int scale;              /* sigma scale, Q8 (0: 256), for a picture scaled up after the effect */
    unsigned int sigma[3];           /* near, mid, far sigmas, Q16 of the raster width, increasing */
    unsigned int weight[3];          /* w_n, w_m, w_f, Q16 */
    unsigned int eta;                /* Q12: 4096, or 3482 (0.85) for BLACK's absorbing specks */
    unsigned int passes;             /* box passes per axis, 1..4 (the prototype uses 3) */
    unsigned int saturation;         /* Q12 (4096: none) */
    unsigned int gain[3];            /* linear RGB gains of the whole picture, Q12 (4096: none) */
    unsigned int knee;               /* shoulder knee, linear luminance Q16 */
    unsigned int core_gain;          /* Cg, Q8 (16: 4096) */
    unsigned int shoulder_gain;      /* A, the shoulder's largest multiplier, 2..4096 */
    unsigned int core_radius;        /* dilation radius in pixels at a width of 1280 */
    unsigned int clip_window;        /* occupancy box radius, Q16 of the cell plane's width */
    unsigned int ring_radius;        /* ring radius in cells, 1..4 */
    unsigned int ring_power;         /* chroma exponent of the core ring, 1..32 */
    unsigned int veil;               /* Q16 of the image's mean linear RGB, added in the shadows */
    unsigned int lift;               /* linear Q16, added in the shadows */
    /* 1: only the highlights diffuse: the fields carry the bright cores' extension alone, the picture keeps all
     * its direct light (d = 1) and nothing softens the rest. 0: the whole picture diffuses. */
    unsigned int highlights;
};

#define X70_MIST_E_STEPS 16          /* gate steps of the shoulder table */
struct x70_mist_tables {
    unsigned int ready;
    unsigned int draft;           /* bit 0: draft shot (768-wide: 2-pass near blur, reciprocal table); bit 1:
                                     reciprocal table built; bit 2: force the full-size path (tests) */
    unsigned short linear[256];      /* Q16 linear light of each code (sRGB) */
    unsigned short midpoint[256];    /* Q16 linear light of code - 0.5 (encode's bounds; [0] unused) */
    unsigned char inverse[4096];     /* the code of linear light (i << 4): encode's starting point */
    unsigned short shadow[256];      /* Q16 shadow weight 1 - s((Y - .08) / .22) of each luma code */
    unsigned short retain[256];      /* Q16 below-knee retention 1 - s((Y - knee) / .08) of each luma code */
    unsigned short chroma[256];      /* Q16 (c / 255) ^ ring_power */
    unsigned short shoulder[256][X70_MIST_E_STEPS + 1];   /* Q12 e / Y by linear luminance bin and gate */
    unsigned char direct[256];       /* luma code of d * I * gain, for the halo's chroma */
    short overall[2];                /* Cb, Cr per luma of the gain's color, Q12 */
    unsigned short dither[256];      /* 16 x 16 ordered dither of the light code's fraction, Q16 */
    unsigned int veil_built;         /* the shadow light (Q16) look[] holds, or ~0 */
    /* [0][luma][light code]: output luma; [1][...]: chroma scale (Q7); [2][...]: the luma the fields' light
     * adds (its chroma). One base for the compositing loop. */
    unsigned char look[3][256][256];
    /* Working values (here, not on the caller's stack: the UI task's stack is small). */
    unsigned int scratch_frac[256];
    int scratch_logs[256];
    struct x70_mist_config config;
};

/* Working memory. X70_MIST_PLANES planes of `cells` u16 entries each (at least columns x rows, and twice a
 * half-resolution plane), disjoint and outside the raster; `accumulators` holds `accumulator_capacity` u32
 * (at least X70_MIST_ACCUMULATORS(columns); one core's), `shot` this shot's sums (zero it before
 * the first extraction). */
struct x70_mist_shot {
    unsigned long long image[3];     /* linear RGB (Q16) of every sampled pixel */
    unsigned int samples;
    unsigned int active;             /* cells with an extension (the analysis) */
    unsigned int flags;              /* the analysis's findings */
    unsigned int step, cursor;       /* x70_mist_step's position */
    unsigned int veil;               /* this shot's shadow light (the light stage) */
    int lit;                         /* lit cells (the light stage) */
    unsigned int hmax;               /* the highest cell light code (a draft's deferred tables) */
};
#define X70_MIST_PLANES 9
/* The ring radius in cells is at most 4 whatever the cell size. */
#define X70_MIST_ACCUMULATORS(columns) ((columns) * (14u + 6u * 9u + 5u * 5u) + 2048u)
struct x70_mist_workspace {
    unsigned short *plane[X70_MIST_PLANES];
    unsigned int cells;
    unsigned int *accumulators;
    unsigned int accumulator_capacity;
    struct x70_mist_shot *shot;
};

struct x70_mist_raster {
    unsigned char *data;
    unsigned int width, height, stride;
    unsigned int gray;               /* 1: a monochrome film's picture, which the filter's color does not tint */
};

/* Validates the configuration and builds the fixed tables (the composite look and shoulder tables are built
 * by the light and source stages from the shot's raster): 0 or -22. */
int x70_mist_prepare(const struct x70_mist_config *, struct x70_mist_tables *);
/* Cell geometry: 0 or -22. */
int x70_mist_cells(const struct x70_mist_raster *, const struct x70_mist_tables *, unsigned int *columns,
    unsigned int *rows);
/* 1. Cell rows first..first+count-1: 0, -22, or -12 for a short workspace. */
int x70_mist_extract(const struct x70_mist_raster *, const struct x70_mist_tables *,
    const struct x70_mist_workspace *, unsigned int first, unsigned int count);
/* 2. After every cell row is extracted: 0 or -22. */
int x70_mist_analyse(const struct x70_mist_raster *, const struct x70_mist_tables *,
    const struct x70_mist_workspace *);
/* 3. Cell rows first..first+count-1 after the analysis, every row once and in order (a row's ring color
 * waits for the rows below it): 0 or -22. */
int x70_mist_source(const struct x70_mist_raster *, const struct x70_mist_tables *,
    const struct x70_mist_workspace *, unsigned int first, unsigned int count);
/* 4. Plane 0..5 (base R, G, B, extension R, G, B) after every source row: 0 or -22. */
int x70_mist_blur(const struct x70_mist_raster *, const struct x70_mist_tables *,
    const struct x70_mist_workspace *, unsigned int plane);
/* 5. After the six blurs: the light into planes 0 (code | Cb Q7 + 128 << 8) and 1 (Cr Q7 + 128), and the
 * shot's veil in the tables (rebuilt when it changed: writes `tables`). Lit cells, or -22. */
int x70_mist_light(const struct x70_mist_raster *, struct x70_mist_tables *,
    const struct x70_mist_workspace *);
/* 6. Tile rows first..first+count-1 of rows + 1: 0 or -22. */
int x70_mist_composite(const struct x70_mist_raster *, const struct x70_mist_tables *,
    const struct x70_mist_workspace *, unsigned int first, unsigned int count);
/* Compositing by pixel rows, for a caller that splits the rows between cores: x70_mist_composite_begin once
 * (after the light stage; it writes the accumulators' compositing context), then x70_mist_composite_rows for
 * any rows, in any order, each exactly once: `count` raster rows from `first`, whose pixels are at `rows`
 * (the raster's own, or a copy), `stride` bytes apart. Lane 0 or 1: rows run at the same time must use
 * different lanes (each lane writes only its own part of the accumulators, on its own cache lines). */
int x70_mist_composite_begin(const struct x70_mist_raster *, const struct x70_mist_tables *,
    const struct x70_mist_workspace *);
int x70_mist_composite_rows(const struct x70_mist_raster *, const struct x70_mist_tables *,
    const struct x70_mist_workspace *, unsigned char *rows, unsigned int count, unsigned int stride,
    unsigned int first, unsigned int lane);
/* x70_mist_begin and every step before the compositing, then x70_mist_composite_begin: the caller composites
 * the rows itself (x70_mist_composite_rows). 0 or a negative error. */
int x70_mist_until_composite(const struct x70_mist_raster *, struct x70_mist_tables *,
    const struct x70_mist_workspace *);
/* Every stage on the calling core: 0 or a negative error. */
int x70_mist_process(const struct x70_mist_raster *, struct x70_mist_tables *, const struct x70_mist_workspace *);

/* Resumable steps: x70_mist_begin starts a shot (zeroes w->shot); each x70_mist_step call then runs up to `units`
 * bounded units of work and returns 1 while work remains, 0 when the raster is done, or a negative error. A unit
 * is one cell row of extraction, source or light, one phase of the analysis, one sixth of a field's blur, one
 * band of the veil's table rows, or one tile row of compositing (each at most a few million instructions at
 * 4896 x 3264, most far less). The output is byte-identical however the work is sliced; the state lives in
 * the workspace (keep it, the raster and the tables untouched between calls). x70_mist_process runs it all. */
int x70_mist_begin(const struct x70_mist_raster *, const struct x70_mist_tables *, const struct x70_mist_workspace *);
int x70_mist_step(const struct x70_mist_raster *, struct x70_mist_tables *, const struct x70_mist_workspace *,
    unsigned int units);

/* MIST FILTER as a user setting: type and grade resolved through the style table (mist_table.generated.h,
 * generated from params.json, the prototype's table; retune by replacing it and running generate.py). OFF is
 * grade 0: no configuration (-22), the caller runs nothing. Returns 0 or -22. */
enum x70_mist_type { X70_MIST_BLACK, X70_MIST_WHITE, X70_MIST_WARM, X70_MIST_TYPES };
enum x70_mist_grade { X70_MIST_OFF, X70_MIST_EIGHTH, X70_MIST_QUARTER, X70_MIST_HALF, X70_MIST_FULL,
                      X70_MIST_GRADES };
int x70_mist_setting_config(unsigned int type, unsigned int grade, struct x70_mist_config *output);
/* HIGHLIGHTS ONLY (0 OFF, 1 ON: config.highlights, without the shadows' veil and lift) and SPREAD (the three
 * sigmas: NORMAL, SMALL x 0.6, LARGE x 1.6) on a configuration x70_mist_setting_config resolved: 0 or -22. */
enum x70_mist_spread { X70_MIST_SPREAD_NORMAL, X70_MIST_SPREAD_SMALL, X70_MIST_SPREAD_LARGE, X70_MIST_SPREADS };
int x70_mist_setting_shape(unsigned int highlights, unsigned int spread, struct x70_mist_config *output);
#endif

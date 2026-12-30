#ifndef X70_HALATION_CORE_H
#define X70_HALATION_CORE_H
/* Light-source halation on a packed Y0 Y1 Cb Cr raster (camera-independent).
 *
 * 1. Extraction reads every other row once and sums, per reduction cell,
 *    the highlight excess above `threshold` and the linear luma.
 * 2. The mask stage (reduced resolution) pools each cell's excess
 *    compressively, so small clipped cores count nearly as much as large
 *    ones, and weights it by how dark the darkest area within `ring`
 *    cells is (the mean linear luma over `dark_radius` cells, in frame;
 *    small dark details on a bright surface do not count): clipped sources of any size glow
 *    from their edges against darker surroundings (lamps, a flashlight's
 *    hot spot, a window in a dim room), while the interior of a large
 *    clipped area and bright surfaces among bright ones do not, and
 *    unclipped white walls have no source. It then spreads the source three ways: a
 *    narrow orange core, a wide halo and a wider red halo, and removes a
 *    soft knee and bounds the broad light before gain.
 * 3. Compositing interpolates the cell light per pixel with a cubic B-spline (smooth to the
 *    second derivative, so no trace of the cell grid; a forward-differenced cubic along
 *    each row) and adds it in linear light through a dithered luma table; warm light also moves chroma
 *    in proportion to the luma added. Clipped pixels gain nothing.
 * Tiles without light are skipped, so compositing cost follows the lit area.
 *
 * Buffers are word-aligned and strides are bytes; processing is in place.
 * Extraction and compositing take row ranges so two cores can split them;
 * the caller owns cores, caches and synchronization. */

/* CELLS: each cell has its own color, Q8 per luma added, Cb in plane[1] and Cr in plane[3]. A light that fills the
 * planes sets it (the glow, x70_halation_glow.h); x70_halo_prepare does not take it. */
enum x70_halo_tint { X70_HALO_TINT_NEUTRAL, X70_HALO_TINT_WARM, X70_HALO_TINT_RED, X70_HALO_TINT_CELLS };

struct x70_halo_config {
    unsigned int threshold;        /* luma where excess starts, 128..250 */
    unsigned int pool;             /* pooling exponent, Q8, 16..256 */
    /* Where FM_HALATION_EVEN is 1 (the X-T4), ring, surround_dark and surround_bright are the even source's (halation.c):
     * the reach of its maps in cells, and the scene's brightness with full and with no weight, Q8 of linear luma 0.25;
     * dark_radius is not used. Such a build's extraction writes the excess with 6 fraction bits, 0..1023. */
    unsigned int ring;             /* surround radius, cells, 1..64: darkest cell within it */
    unsigned int surround_dark;    /* linear-luma Q8 surround with full weight */
    unsigned int surround_bright;  /* surround with no weight (> dark, <= 255) */
    unsigned int core_radius, halo_radius, red_radius;  /* box radii, cells, 1..16 */
    unsigned int core_weight, halo_weight, red_weight;  /* Q8, <= 1024 */
    unsigned int gain;             /* Q8 strength, <= 1024; 0 adds nothing */
    unsigned int floor;            /* Q16 soft-knee scale */
    unsigned int tint;             /* x70_halo_tint */
    unsigned int reduction;        /* cell size, a multiple of 4 from 4 to 64 */
    unsigned int dark_radius;      /* box radius of the area brightness the surround takes, cells, 1..16 */
    /* Spread scale, Q8, 64..512 (0: 256). Every radius above (ring, dark_radius and the three spreads, and
     * the source's denoising box of one cell) is multiplied by it: the spreads to fractional radii (a box
     * whose end taps weigh the fraction), ring and dark_radius rounded to whole cells (at least 1). With a
     * smaller cell (reduction), it keeps every radius's size in pixels: a caller whose picture is scaled up
     * after the glow (a digital teleconverter) shrinks the cell and the radii together, and the glow keeps
     * its size in the saved picture. At 256 every stage is the integer one. */
    unsigned int scale;
    /* Glow size, Q8, 64..256 (0: 256): multiplies only the three spreads, on top of `scale`, so a smaller
     * glow keeps the same sources (ring, dark_radius and the denoising box are unchanged). */
    unsigned int spread;
    /* Light codes below it become 0 (no glow, no lit cell): 0 or 1 keeps every code. A body that drops
     * the faintest veil (X30: 5, codes 1-4) composites fewer tiles. */
    unsigned int min_code;
    /* 0: one glow value per pixel. 1: one per 2 x 2 block, the light (walk and dither) of the block's top
     * left pixel through the glow table on each pixel's own Y; the color keeps its per-row terms. The X30's
     * FAST look (owner-approved 2026-11-12): about 40% fewer instructions per pair. Only a kernel built with
     * FM_HALATION_HALF has it; the others draw every pixel. */
    unsigned int half;
};

#define X70_HALO_TINT_STEPS 64
struct x70_halo_tables {
    unsigned int ready;
    unsigned int extract[256];           /* excess8 << 16 | linear8 */
    unsigned short linear[512];          /* Q16 linear light of code k/2, k <= 510 */
    unsigned short pool[256];            /* Q16 (i/255)^pool */
    unsigned short weight[256];          /* Q16 surround weight */
    short tint[X70_HALO_TINT_STEPS + 1][2];  /* Cb, Cr per luma added, Q8 */
    unsigned char add[256][256];         /* luma added to Y by each 8-bit light code */
    struct x70_halo_config config;
};

/* Reduced-resolution planes: four of `cells` u16 entries and a u32 row of
 * `column_capacity` entries, all disjoint and outside the raster. */
struct x70_halo_workspace {
    unsigned short *plane[4];
    unsigned int cells;
    unsigned int *columns;
    unsigned int column_capacity;
};

struct x70_halo_raster {
    unsigned char *data;
    unsigned int width, height, stride;
};

/* Validates the configuration and builds the tables. Returns 0 or -22. */
int x70_halo_prepare(const struct x70_halo_config *, struct x70_halo_tables *);

/* A raster's cell planes as x70_halo_extract writes them: excess and linear, columns * rows u16 entries
 * each (Q8 averages), each cell `cell` pixels wide in the raster. */
struct x70_halo_cell_planes {
    unsigned short *excess, *linear;
    unsigned int columns, rows, cell;
};

/* Maps measured cell planes onto another raster's cell grid over the same picture rectangle (width x height
 * pixels at the source raster's scale; target_width x target_height at the target raster's). Each target
 * entry is the area-weighted mean of the source entries overlapping its cell, rounded to nearest; the
 * source grid is whole `from->cell` pixels per cell (the last row or column may be partial), the target
 * cells scale the target raster's pixels (cell size `to->cell`) onto the picture. Every target cell must
 * cover at least one source pixel. Returns 0 or -22. */
int x70_halo_map_cells(const struct x70_halo_cell_planes *, unsigned int width, unsigned int height,
    const struct x70_halo_cell_planes *, unsigned int target_width, unsigned int target_height);

/* A preview draft's lights from the full plane, in the pass's own workspace and tables: extract source
 * (width x height, stride bytes) at cell_full pixels per cell into workspace planes 0 and 1 (the tables are
 * ready and the workspace has room for the full grid and its columns), map those cell planes onto the
 * target raster's grid (the tables config's reduction, which is restored) into planes 2 and 3, then keep
 * the two target planes in planes 0 and 1. The mask then runs on them as if extraction had produced them.
 * Returns 0, -22 or -12. */
int x70_halo_measure_draft(const unsigned char *plane, unsigned int width, unsigned int height,
    unsigned int stride, struct x70_halo_tables *t, struct x70_halo_workspace *w, unsigned int *accumulators,
    unsigned int cell_full, unsigned int target_width, unsigned int target_height);

/* Cell geometry of a raster: 0, or -22 for an invalid raster or tables. */
int x70_halo_cells(const struct x70_halo_raster *, const struct x70_halo_tables *,
    unsigned int *columns, unsigned int *rows);

/* Cell rows first..first+count-1 into plane[0] (excess) and plane[1]
 * (linear luma). `accumulators` holds 2 * columns u32 entries owned by the
 * calling core. Returns 0, -22, or -12 when the workspace is too small. */
int x70_halo_extract(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *, unsigned int first, unsigned int count,
    unsigned int *accumulators);

/* After every cell row is extracted: cell light (code | tint << 8) into
 * plane[2]. Returns the number of lit cells, or -22 / -12. */
int x70_halo_mask(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *);
/* The mask in three steps, for two cores: x70_halo_mask is source, the three spreads, light.
 *
 * x70_halo_mask_source: the pooled, surround-weighted and denoised source into plane[0], and the
 * rectangle [x0, x1) x [y0, y1) of cells outside which the light is 0. Returns 1 with *spreads set, 0 when
 * no cell can glow (plane[2] cleared, the mask is done), or -22 / -12. It uses every plane and columns. */
enum { X70_HALO_SPREAD_CORE, X70_HALO_SPREAD_HALO, X70_HALO_SPREAD_RED };
struct x70_halo_spreads {
    unsigned int x0, x1, y0, y1;      /* cells */
    unsigned int stride, rows;        /* plane entries per row, rows */
    unsigned int q8[3];               /* X70_HALO_SPREAD_* box radii, Q8 cells */
};
int x70_halo_mask_source(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *, struct x70_halo_spreads *spreads);
/* One spread (X70_HALO_SPREAD_*) of src's rectangle into dst's (dst may be src). Every pointer is a
 * plane's first entry; only the rectangle of dst and of temporary (a plane neither src nor dst) and
 * `columns` (stride u32 entries) are written. */
void x70_halo_spread(const struct x70_halo_spreads *, unsigned int which, const unsigned short *src,
    unsigned short *dst, unsigned short *temporary, unsigned int *columns);
/* The cell light into plane[2] (none of core, halo, red) from the three spreads. Returns the lit cells. */
int x70_halo_mask_light(const struct x70_halo_tables *, const struct x70_halo_workspace *,
    const struct x70_halo_spreads *, const unsigned short *core, const unsigned short *halo,
    const unsigned short *red);

/* Tile rows first..first+count-1 of rows + 1. Tile row t spans pixel rows
 * (t-1)*r + r/2 .. t*r + r/2 - 1, clipped to the raster. Returns the number
 * of lit tiles, or -22. */
int x70_halo_composite(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *, unsigned int first, unsigned int count);

/* Two-core compositing, after the mask.
 *
 * Lit cells, and the pixel rectangle bounds[0..3] = x0, y0, x1, y1 (ends exclusive; x0, y0 and x1 even,
 * on tile edges or the raster's) outside which compositing changes nothing; bounds is written only when
 * a cell is lit. Returns the lit cells (0: none), or -22. */
int x70_halo_lit_bounds(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *, unsigned int *bounds);

/* Compositing by pixel rows, for a split into row bands: raster rows y..y+count-1, columns x0..x1-1 (x0
 * and x1 even, y even when config.half), whose bytes are at `rows` (pixel x0 of row y; the raster's own
 * rows or a copy of them), p->stride apart. It reads those bytes, the tables and plane[2], and writes
 * only those bytes (and `walks`). Any split into such row ranges, with columns holding every lit tile's,
 * gives the bytes x70_halo_composite gives. `walks` (optional, word-aligned, X70_HALO_WALKS_BYTES of the
 * cell columns; its first word 0 before each shot's first call) keeps the last tile row a call set up:
 * its lit tiles and, per tile, the tile row's walk at its first row and the walk as the call's band
 * left it, so every later call of the same caller on that tile row sets no tile up again. Returns the
 * tile pieces composited, or -22. */
#define X70_HALO_WALK_HEADER 672u
#define X70_HALO_WALK_BYTES 256u       /* a tile column's kept walks: 4 words and two 16-word tile walks */
#define X70_HALO_WALKS_BYTES(columns) (X70_HALO_WALK_HEADER + ((columns) + 1u) * X70_HALO_WALK_BYTES)
int x70_halo_composite_rows(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *, unsigned int y, unsigned int count, unsigned char *rows,
    unsigned int x0, unsigned int x1, unsigned int *walks);

/* The spread scale (config.scale, Q8, 64..512) for a picture scaled up by 4096 / zoom (Q12) after the glow, drawn
 * with cells of `cell` pixels where the unzoomed glow uses `base`, for a glow size `spread` (config.spread, Q8; 0:
 * 256). Shrinking the radii by base x zoom / 4096 / cell alone leaves the glow wider in the saved picture: the
 * composite's interpolation between cells, about one cell wide whatever the radii, is scaled up with the picture.
 * So the radii shrink further, by (256 - that scale) x 60 / spread: the smaller the glow, the larger that cell's
 * share. Fitted on the host engine (tests/test_zoom.py): within 3 % of the unzoomed glow's spread at every size at
 * 35 and 50 mm on the X70. 4096 with cell == base: 256. */
unsigned int x70_halo_zoom_scale(unsigned int zoom, unsigned int base, unsigned int cell, unsigned int spread);

/* All stages on the calling core: lit cells, or a negative error. */
int x70_halo_process(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *, unsigned int *accumulators);
#endif

#ifndef X70_CLARITY_H
#define X70_CLARITY_H
/* Clarity on a packed Y0 Y1 Cb Cr raster (camera-independent): the X100VI 1.31 CLARITY kernel,
 * strength -5..+5.
 *
 * Analysis builds the base B on a grid of cells (4, 8, 16 or 32 pixels square) from the cell means S
 * (x70_clarity_means: the rounded Q8 mean luma of every fourth row, every other pixel pair):
 *   - the levels are S blurred by up to three box filters (replicated borders) to sigma 45 (EDGE), 96 (FLAT)
 *     and 194 (COARSE) pixels of the X100VI's 7728-pixel frame, its /64, /128 and /256 levels, scaled to
 *     the raster (X70_CLARITY_FRAME_WIDTH);
 *   - the edge map takes four samples a cell (at a quarter and three quarters of its extent in x and y),
 *     255 where |Y - COARSE| > 100 and 128 elsewhere, averaged in the cell and blurred to sigma 183 (MAP),
 *     rounded to a code;
 *   - B = FLAT + (EDGE - FLAT) (M - 128) / 128 (Q8): FLAT in flat areas, moving toward EDGE near large
 *     edges.
 *
 * Rows (x70_clarity_rows) interpolate B bilinearly at each pixel pair's center (cell centers, clamped at
 * the borders), to a code, and set each luma sample to
 *   Y + trunc(w[tone] knee(0.9 (Y - B)) / 128), clipped to 0..255,
 * where knee keeps +-20 codes and halves the detail beyond and w is recfClarityStill's weight for
 * s = 10 |value| (negative for a negative value). The law reads w at max(R, G, B) per sample; the rows read it
 * at tone = min(Y + tone_base, 255) for every pair: the shot's commonest chroma term, 3 on a neutral scene
 * (no chroma term per sample). Truncation makes +v and -v exact opposites before the clip. Chroma never
 * changes.
 * All arithmetic is 32-bit integer: any split of the rows gives the same bytes.
 *
 * The caller owns cores, caches and synchronization; processing is in place. */
/* The CLARITY row's range. */
#define X70_CLARITY_MIN (-5)
#define X70_CLARITY_MAX 5

/* Capacity: the X70's 4896 x 3264 plane at 32-pixel cells. A target header may raise all four
 * (x100f-212: 6000 x 4000, 188 x 125 cells); the cells stay at most 32 pixels. */
#ifndef X70_CLARITY_MAX_COLUMNS
#define X70_CLARITY_MAX_COLUMNS 153u
#define X70_CLARITY_MAX_ROWS 102u
#endif
#ifndef X70_CLARITY_MAX_WIDTH
#define X70_CLARITY_MAX_WIDTH 4896u
#define X70_CLARITY_MAX_HEIGHT 3264u
#endif
#define X70_CLARITY_MAX_CELLS (X70_CLARITY_MAX_COLUMNS * X70_CLARITY_MAX_ROWS)
/* The levels' sigma squared, pixels of the X100VI's frame. A W x H raster blurs them at the frame zoom
 * (4096 span + FRAME_WIDTH / 2) / FRAME_WIDTH (Q12), span = max(W, 3 H / 2): the width of the 3:2 picture
 * it covers, so a cropped aspect keeps the frame's levels. The still passes blur at the zoom of the whole
 * plane times the saved scale (x70_clarity_picture_zoom): a teleconverter window scaled up afterwards keeps
 * the levels' size in the saved picture, and one saved at its own size keeps their size in plane pixels. */
#define X70_CLARITY_FRAME_WIDTH 7728u
#define X70_CLARITY_EDGE_VARIANCE 2053u
#define X70_CLARITY_FLAT_VARIANCE 9271u
#define X70_CLARITY_COARSE_VARIANCE 37693u
#define X70_CLARITY_MAP_VARIANCE 33525u
/* |w| is at most 10 x 5. */
#define X70_CLARITY_WEIGHT_ROWS 51

/* What the rows need, readable by both cores. */
struct x70_clarity_shot {
    unsigned int width, height;              /* pixels */
    unsigned int shift;                      /* cell size is 1 << shift, 2..5 */
    unsigned int columns, rows;              /* cells */
    /* Every weight is read at min(Y + tone_base, 255): max(R, G, B) - Y at the commonest chroma of the shot's
     * tone cells. A tone cell is one cell square, half a cell left of the cells; its chroma is the mean of 16
     * taps, rows (2 j + 1) cell / 8 and pairs (2 i + 1) cell / 16 into it (i, j 0..3, clamped to the raster). */
    unsigned int tone_base;
    unsigned int quiet;                      /* every correction is 0 where |Y - B| <= quiet */
    /* trunc(w knee(0.9 i) / 128) by |w| and i + 256, i = Y - B (-255..255). */
    signed char table[X70_CLARITY_WEIGHT_ROWS][512];
    /* A gray pixel's Y corrected, clipped, by B and Y; the edge map's codes during x70_clarity_base. */
    unsigned char gray[256][256];
    unsigned short base[X70_CLARITY_MAX_CELLS];       /* B, rows * columns Q8 codes */
    unsigned int zoom;                       /* the frame zoom the levels blur at, Q12; the raster's own by default */
};

/* Analysis scratch, owned by the calling core: the coarse level, then the blurred edge map, then the
 * flat level. The means S live in shot->base until B replaces them, and the edge map in codes in
 * shot->gray until x70_clarity_prepare fills it. */
struct x70_clarity_scratch {
    unsigned short plane[X70_CLARITY_MAX_CELLS];
    unsigned int sums[X70_CLARITY_MAX_COLUMNS];
    unsigned int chroma[2 * (X70_CLARITY_MAX_COLUMNS + 1)];  /* a tone cell row's Cb sums, then its Cr sums */
    unsigned short terms[256];                               /* tone cells by chroma term */
};

/* Fills w for a strength, by max(R, G, B) 0..255; 0, or -22 outside -5..+5. */
int x70_clarity_gains(int value, int gain[256]);

/* Fills shot's correction table for a strength, at any time: 0, or -22 outside -5..+5. */
int x70_clarity_table(int value, struct x70_clarity_shot *shot);
/* Fills shot's gray table from that correction table, after x70_clarity_base (which keeps the edge map in
 * the gray table and sets tone_base). */
void x70_clarity_gray(int value, struct x70_clarity_shot *shot);
/* x70_clarity_table, then x70_clarity_gray. 0, or -22. */
int x70_clarity_prepare(int value, struct x70_clarity_shot *shot);

/* The frame zoom (Q12) for a W x H picture whose pixels are saved at saved_scale_q12 window pixels per saved
 * pixel (4096: at their own size): the span of the picture, max(W, 3 H / 2), times that scale, over the frame
 * width. A caller that knows the picture sets shot->zoom to it after the geometry. */
unsigned int x70_clarity_picture_zoom(unsigned int width, unsigned int height, unsigned int saved_scale_q12);

/* Cell shift for a raster: 0, or -22 for a width that is odd or above the maximum width or a height
 * above the maximum height. */
int x70_clarity_shift(unsigned int width, unsigned int height, unsigned int *shift);

/* Reads the raster (stride bytes per row, word-aligned) and fills shot's geometry and base. 0, or -22. */
int x70_clarity_analyze(const unsigned char *data, unsigned int width, unsigned int height,
                        unsigned int stride, struct x70_clarity_shot *shot,
                        struct x70_clarity_scratch *scratch);

/* x70_clarity_analyze in three steps, so the means can be split between cores (any split of the cell rows
 * gives the same bytes). Geometry fills shot's size, shift, columns and rows: 0, or -22. Means writes S, the
 * rounded Q8 mean luma of each cell, for cell rows first..end-1 to means (columns per row, starting at row
 * first), with sums (columns) as scratch; it reads only the raster. Base turns S in shot->base into B,
 * reading the raster again for the edge map. */
int x70_clarity_geometry(unsigned int width, unsigned int height, struct x70_clarity_shot *shot);
void x70_clarity_means(const unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                       unsigned int shift, unsigned int first, unsigned int end, unsigned short *means,
                       unsigned int *sums, unsigned int *chroma, unsigned short *terms);
/* Counts the chroma terms of tone cell rows first..end-1 into terms (256), reading the raster's 16 taps a tone
 * cell. x70_clarity_means counts the same terms; x70_clarity_base takes the commonest from scratch->terms. */
void x70_clarity_tone_count(const unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                            unsigned int shift, unsigned int first, unsigned int end, unsigned short *terms);
void x70_clarity_base(const unsigned char *data, unsigned int stride, struct x70_clarity_shot *shot,
                      struct x70_clarity_scratch *scratch);

/* The three box radii (cells, largest first, each 0..256 >> shift) that blur S to sigma squared `variance`
 * pixels times zoom squared (Q12, the frame zoom) at a cell shift. */
void x70_clarity_blur_radii(unsigned int variance, unsigned int shift, unsigned int zoom, unsigned int radii[3]);

/* The plane's rows first_row..first_row+count-1, at `rows`, stride bytes apart. */
void x70_clarity_rows(const struct x70_clarity_shot *shot, unsigned char *rows, unsigned int count,
                      unsigned int stride, unsigned int first_row);
#endif

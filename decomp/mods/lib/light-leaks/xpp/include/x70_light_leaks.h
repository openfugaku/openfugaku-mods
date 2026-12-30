#ifndef X70_LIGHT_LEAKS_H
#define X70_LIGHT_LEAKS_H
/* Film-camera light leaks and an "expired film" look on a packed
 * Y0 Y1 Cb Cr raster (camera-independent; two pixels per 32-bit word, byte 0
 * first).
 *
 * A shot's look is a small plan drawn from a seed (x70_leak_plan): zero to
 * three leaks, each a soft elliptical glow whose color runs from a hot core
 * to a cooler fringe, and, with
 * `expired`, three 256-entry maps (luma, Cb, Cr) that lift the blacks,
 * flatten contrast, desaturate a little and add a slight color cast.
 *
 * Two models draw the plan. The legacy one (x70_leak_plan_draw, RANDOM OFF)
 * centers axis-aligned bell-shaped glows on an edge or a corner, one to three
 * per frame, at a narrow strength band per level. The random one
 * (x70_leak_plan_draw_random, RANDOM ON) draws a type per frame (none 10%,
 * corner bloom 20, edge streak 42, diagonal flare 18, soft wash 10), one to
 * three rotated ellipses with a plateau (a flat core with a soft edge), a
 * strength skewed toward faint and a hue jittered around the chosen COLOR;
 * its geometry is in units of the raster's height, so every aspect works.
 *
 * Applying the plan (x70_leak_apply) evaluates the leaks once at the nodes
 * of a 64-pixel grid (at most 80 x 53 nodes, a few thousand evaluations),
 * then upsamples them per pixel (legacy: smoothstep weights; random:
 * bilinear, so a steep band edge has no terraces) and screens them
 * over the picture in YCbCr: Y += L (255 - Y) / 255, and Cb and Cr move by
 * the light's own chroma, scaled the same way, so shadows take the light
 * and white stays white. A coordinate hash dithers the fraction, so the
 * result is the same for any order of tiles. Tiles with no light and no
 * expired maps are not touched.
 *
 * The caller owns the raster, the field memory and the caches. The same
 * seed, level, color, expired flag and raster always give the same bytes. */

/* LOW and HIGH keep the values SUBTLE and STRONG had; MID was added after them. */
enum x70_leak_level { X70_LEAK_OFF, X70_LEAK_LOW, X70_LEAK_HIGH, X70_LEAK_MID, X70_LEAK_LEVELS };
/* This kernel has the random model (x70_leak_plan_draw_random) and MID. */
#define X70_LEAK_RANDOM_MODEL 1
#define X70_LEAK_SUBTLE X70_LEAK_LOW
#define X70_LEAK_STRONG X70_LEAK_HIGH
enum x70_leak_color { X70_LEAK_WARM, X70_LEAK_RED, X70_LEAK_RAINBOW, X70_LEAK_COLORS };

#define X70_LEAK_CELL 64u
#define X70_LEAK_NODE_COLUMNS 96u        /* 6000 / 64 + 2 rounded up */
#define X70_LEAK_NODE_ROWS 65u           /* 4000 / 64 + 2 rounded up */
#define X70_LEAK_BLOBS_MAX 3u
#define X70_LEAK_LIGHT_MAX 200      /* the most luma the light adds to black, however many leaks overlap */
/* Random model: a primary leak's strength (Q8) is at least this, at most the
 * level's scale (LOW 115, MID 179, HIGH 256), skewed toward faint. */
#define X70_LEAK_STRENGTH_FLOOR 20u
/* Random model: a leak's soft edge spans at least this many grid cells (Q4),
 * so a thin band is smooth between the 64-pixel nodes. */
#define X70_LEAK_EDGE_CELLS_Q4 40u

/* Bounds of the expired look, for tests and documentation. */
#define X70_LEAK_EXPIRED_LIFT_MAX 14u    /* black level, codes */
#define X70_LEAK_EXPIRED_CAST_MAX 8      /* |Cb| and |Cr| offset, codes */
#define X70_LEAK_EXPIRED_SAT_MIN 205u    /* chroma gain, Q8 */

enum x70_leak_kind { X70_LEAK_EDGE_OR_CORNER, X70_LEAK_CORNER, X70_LEAK_STREAK, X70_LEAK_FLARE, X70_LEAK_WASH };

struct x70_leak_blob {
    /* Legacy: Q12 of the width and height. Random: Q12 of the height on both axes. May lie outside the frame. */
    int center_x, center_y;
    /* Legacy: Q8 inverse of the radii (fractions of width and height). Random: Q8 inverse of the long and
     * short radii (in heights), along and across the rotated axis. */
    unsigned int inverse_x, inverse_y;
    unsigned int strength;               /* Q8, <= 256 */
    short ramp[3][3];                    /* Y, Cb, Cr of the light at the core, middle and fringe */
    short cos, sin;                      /* random: Q12 rotation of the long axis */
    unsigned short plateau;              /* random: Q4 >= 16; 16 is the bell, more a flatter core */
    unsigned short kind;                 /* x70_leak_kind */
};

struct x70_leak_plan {
    unsigned int level, color, expired;
    unsigned int blobs;                  /* 0 on a frame without a leak */
    struct x70_leak_blob blob[X70_LEAK_BLOBS_MAX];
    unsigned char luma[256], cb[256], cr[256];   /* the expired look; identity when not expired */
    unsigned int lift, saturation;       /* the expired look's parameters (black level, Q8 chroma gain) */
    int cast_cb, cast_cr;
    unsigned int random;                 /* 1: drawn by the random model */
    unsigned int aspect;                 /* random: Q12 width / height the plan was drawn for */
};

/* Nodes of the light, row-major with X70_LEAK_NODE_COLUMNS per row. */
struct x70_leak_field {
    unsigned char y[X70_LEAK_NODE_COLUMNS * X70_LEAK_NODE_ROWS];
    signed char cb[X70_LEAK_NODE_COLUMNS * X70_LEAK_NODE_ROWS];
    signed char cr[X70_LEAK_NODE_COLUMNS * X70_LEAK_NODE_ROWS];
};

struct x70_leak_raster {
    unsigned char *data;
    unsigned int width, height, stride;  /* width even; stride in bytes, a multiple of 4 */
};

/* Draws a shot's plan from `seed`. A level of OFF draws no leak. */
void x70_leak_plan_draw(struct x70_leak_plan *, unsigned int seed, unsigned int level,
                        unsigned int color, unsigned int expired);

/* The random model for a raster of width x height (its aspect places the
 * leaks; its height sets the smallest soft edge). Same arguments, same plan. */
void x70_leak_plan_draw_random(struct x70_leak_plan *, unsigned int seed, unsigned int level,
                               unsigned int color, unsigned int expired, unsigned int width,
                               unsigned int height);

/* Mirrors the plan's leaks left to right (a diptych's second picture). */
void x70_leak_plan_mirror(struct x70_leak_plan *);

/* 1 when the plan changes pixels (a leak or the expired look). */
int x70_leak_plan_active(const struct x70_leak_plan *);

/* Evaluates the leaks at the grid nodes of a raster of this size: 0, or -22
 * for a raster larger than the field. */
int x70_leak_field_build(const struct x70_leak_plan *, unsigned int width, unsigned int height,
                         struct x70_leak_field *);

void x70_leak_rows(const struct x70_leak_plan *, const struct x70_leak_field *, unsigned char *rows,
                   unsigned int stride, unsigned int width, unsigned int first, unsigned int count);
int x70_leak_tiles(const struct x70_leak_plan *, const struct x70_leak_field *, unsigned int width, unsigned int height);

/* A 320-pixel preview is too small for 64-pixel nodes. Draw the plan and build the field for the
 * raster this many times larger, then screen the light over the preview's own pixels. */
#define X70_LEAK_SMALL_SCALE 16u
void x70_leak_small_rows(const struct x70_leak_plan *, const struct x70_leak_field *, unsigned char *rows,
                         unsigned int stride, unsigned int width, unsigned int first, unsigned int count);

/* Applies the plan in place: the number of tiles changed, or -22. */
int x70_leak_apply(const struct x70_leak_raster *, const struct x70_leak_plan *, struct x70_leak_field *);
#endif

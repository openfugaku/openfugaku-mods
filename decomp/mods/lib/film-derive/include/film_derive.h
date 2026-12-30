#ifndef FILM_DERIVE_H
#define FILM_DERIVE_H
/* A film's table over the RGB cube, computed from the film's own data instead of stored (camera-independent,
 * no allocation).
 *
 * A table stands in for what the X100VI does after its matrix that this body's one-curve film stage cannot: three
 * channel curves in place of the stage's one, COLOR's level on the chroma 2 x 2 between them and the later steps,
 * then its color bank and 3D table. Each node is a
 * color the stage wrote. film_derive_nodes undoes the stage at the node (its luma bands, its 2 x 2, its curve, to
 * the matrix output), runs the film's channel curves, the 2 x 2 at COLOR's level and the bands on that, and then
 * runs the film's color bank on the result when it has one (a chroma gain 1 + strength x a window on hue x a band
 * gain on luma x a band gain on chroma magnitude; extra_color.measured_stage) and reads `after`, the film's 3D
 * table, at that color with trilinear weights (as the X100VI reads its own 3D tables). So a film ships its three
 * curves, its bank's parameters and at most one table, for every COLOR level. */

#define FILM_DERIVE_SAMPLES 257     /* a channel curve: u14 at matrix outputs 0, 16 ... 4096 of 4096 */
#define FILM_DERIVE_LUT 1025        /* per channel: stage curve output u14 / 16 -> the channel curve's u14 */

/* The stage's form after its matrix, as lib/films' struct film_recipe holds it. */
struct film_derive_stage {
    const short *chroma;            /* 2 x 2 in Q10: Cr from R - Y, Cr from B - Y, Cb from R - Y, Cb from B - Y */
    const unsigned char *bounds;    /* 4 luma band bounds */
    const short *corrections;       /* 5 bands: gain slope per 256 luma codes */
    const unsigned short *gains;    /* 5 bands: chroma gain, 256 = 1 */
    const unsigned char *segments;  /* tone curve: 9 segment widths */
    const unsigned short *points;   /* and its 28 u14 points */
};

/* A color bank. Angles are 1/65536 of a turn of atan2(Cr, Cb); a band group's value at key k is
 * (gain + offset k / 256) / 256 in the band holding k (the number of knots at or below it). */
struct film_derive_bank {
    unsigned short axis, below, above;          /* the window's axis and its half-widths below and above it */
    short strength;                             /* 256 = 1 */
    unsigned char luma_knots[3], chroma_knots[2];
    short luma_offsets[4];
    unsigned short luma_gains[4];
    short chroma_offsets[3];
    unsigned short chroma_gains[3];
};

struct film_derive {
    struct film_derive_stage stage;
    int inverse[4];                             /* the 2 x 2 inverted, Q16 */
    unsigned short lut[3][FILM_DERIVE_LUT];
};

/* Fills d for a stage and the film's three channel curves (R, G, B). 0, or -22 when the stage's 2 x 2 has no
 * inverse (a monochrome film). About 0.4 M instructions. */
int film_derive_prepare(struct film_derive *d, const struct film_derive_stage *stage,
                        const unsigned short channels[3][FILM_DERIVE_SAMPLES]);

/* out: size^3 lib/lut3d LUT3D_RGB_NODE words, red fastest, at knots (3 x size bytes: R, G, B; each rising from 0
 * to 255): each node's change through the film's curves at COLOR's chroma `level` (128 = COLOR 0), then through
 * `bank` (0: none) and then, with `after` (a size^3 node table on the same knots), through that table. */
void film_derive_nodes(const struct film_derive *d, unsigned int level, const struct film_derive_bank *bank,
                       const unsigned int *after, unsigned int size, const unsigned char *knots, unsigned int *out);

/* A color map composed after a node table, in place: each node's output (its color and its change, clipped to the
 * codes) through `map` (Y, Cb and Cr in 1/256 code, the chroma about neutral), as the node's new change. */
void film_derive_then(unsigned int *nodes, unsigned int size, const unsigned char *knots,
                      void (*map)(void *context, int ycc[3]), void *context);
/* A color map composed ahead of a node table: out (not `table`) holds, at each node, the map's change of the node's
 * color and then `table`'s change of the mapped color, read with trilinear weights (0: no table, the map alone). */
void film_derive_before(const unsigned int *table, unsigned int size, const unsigned char *knots,
                        void (*map)(void *context, int ycc[3]), void *context, unsigned int *out);

/* A color stage with its own matrix, three curves and COLOR-dependent chroma.
 * The forward curves are u14, sampled at uniform inputs from 0 to 1. */
struct film_derive_profile {
    float matrix[9], chroma[4], corrections[5], gains[5];
    unsigned char bounds[4];
    const unsigned short (*curves)[FILM_DERIVE_SAMPLES];
};

struct film_derive_profile_pair {
    struct film_derive_profile source, target;
    float inverse_matrix[9], inverse_chroma[4];
    /* Each curve maps a uniform u14 output back to the normalized matrix input.
     * Denser inverse sampling retains steep changes near color clipping. */
    const unsigned short (*inverse_curves)[FILM_DERIVE_LUT];
};

/* Build a residual on a source stage that already applied COLOR. The target's
 * post-COLOR table includes any downstream color map and uses the same knots. */
void film_derive_profiles(const struct film_derive_profile_pair *pair, unsigned int level,
                          const unsigned int *after, unsigned int size,
                          const unsigned char *knots, unsigned int *out);
#endif

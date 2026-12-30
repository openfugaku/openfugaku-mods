#ifndef FILM_TOE_H
#define FILM_TOE_H
/* The X100VI gain row at its own resolution, as a lookup on the developed still's luma.
 *
 * A ported film's HIGHLIGHT / SHADOW / DR row has 40 controls over thirteen segments of the brightness b; this
 * body's gain table has 22 over seven, two of them below b 128 where the X100VI has six, so no table it can load
 * equals the row. lib/films carries each
 * X100VI record into this body's input as 40 controls on the X100VI's own segments (film_toe_rows). For one
 * development, film_toe_lookup runs a gray of every 12-bit brightness through the gain table and tone curve the
 * stage loaded and through the carried row and the film's curve, and gives the stage's 8-bit luma -> the X100VI's,
 * with the factor that luma change puts on chroma. The still pass (toe_pass.c) applies it to every pair before
 * the film's table reads the plane. It is the row's effect on a gray, exact to the 8-bit plane: the X100VI applies
 * the row to linear RGB by brightness before its matrix, so a color whose brightness and luma disagree, and the
 * luma bands (which read the luma before the lookup), differ from it. Pure arithmetic: the host tests compile toe.c
 * unchanged. */
#define FILM_TOE_CONTROLS 40
#define FILM_TOE_GAIN_CONTROLS 22
#define FILM_TOE_CURVE_POINTS 28
#define FILM_TOE_CURVE_SEGMENTS 9

/* One row for a still: per control the anchors at HIGHLIGHT / SHADOW -2, 0, +2 and +4 blended linearly at the
 * shot's setting, as the X100VI blends its records (0x31388f8). h and s are in half steps (-4..8); controls below
 * `split` follow s, the rest h. */
void film_toe_row(unsigned short out[FILM_TOE_CONTROLS], const unsigned short anchors[4][FILM_TOE_CONTROLS],
                  int h, int s, unsigned int split);

struct film_toe_stage {
    const unsigned short *gain;             /* the gain table the stage loaded, 22 controls (512 = x1) */
    const unsigned char *segments;          /* the tone curve it loaded: 9 segment widths (16 << w inputs) */
    const unsigned short *points;           /* and its 28 u14 points */
    const unsigned char *film_segments;     /* the film's own curve (the same unless a setting rewrote it) */
    const unsigned short *film_points;
    const unsigned short *row;              /* film_toe_row's 40 controls */
};

/* The lookup of one development: luma[y] is the X100VI's luma for the stage's y, chroma[y] the Q8 factor on a
 * pair's chroma at mean luma y. Every luma below `first` and above `last` maps to itself with factor 256, so a
 * pair with both lumas on one side of that range is left as it is. */
struct film_toe_table {
    unsigned char luma[256];
    unsigned short chroma[256];
    unsigned char first, last;
};

/* work holds 256 words. Returns 1 when the lookup changes a value, 0 when it is the identity. */
int film_toe_lookup(const struct film_toe_stage *stage, struct film_toe_table *table, unsigned int work[256]);

/* [words, end): each Y0 Y1 Cb Cr pair through the lookup, in place. On the camera both loops are toe_pairs.S:
 * 20.5 instructions a pair, and 7.5 a gray pair (toe.c's C: 34 and 19). */
void film_toe_pairs(unsigned int *words, const unsigned int *end, const struct film_toe_table *table);
/* The same bytes, for a plane that is mostly gray (a monochrome film's): a pair at neutral chroma is two luma
 * lookups, since the factor leaves 128 where it is; any other pair goes through film_toe_pairs. */
void film_toe_gray_pairs(unsigned int *words, const unsigned int *end, const struct film_toe_table *table);
/* toe_pass.c, on a body whose lib/films carries the rows. A development's latched gain stage (lib/film-engine/exr2's struct
 * film_still_gain): whether it is at the default settings, where the toe is dropped (DR100 or DR200, HIGHLIGHT and
 * SHADOW 0, no D RANGE PRIORITY), and its lookup (controls and scratch are working storage); returns
 * film_toe_lookup's result. */
struct FM_FilmStillGain;
int film_toe_plain(const struct FM_FilmStillGain *gain);
int film_toe_table_of(const struct FM_FilmStillGain *gain, struct film_toe_table *out,
                      unsigned short controls[FILM_TOE_CONTROLS], unsigned int scratch[256]);
#endif

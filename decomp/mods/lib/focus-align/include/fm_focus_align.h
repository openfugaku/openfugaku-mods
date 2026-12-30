#ifndef FM_FOCUS_ALIGN_H
#define FM_FOCUS_ALIGN_H
#include "fm_row_crew.h"

/* Focusing changes a lens's field of view a little, and a camera held or bumped turns and shifts a little between shots.
 * This finds by how much between two neighboring shots of a focus series, from all their detail at once, because most of
 * it is blurred: matching single places (lib/image-registration) is several times less exact on such shots.
 *
 * Positions are about the picture's center: what is at x in the first shot is at (1 + scale) * turned(x) + shift in the
 * second, turned by `turn`. */

struct FM_FocusAlign {
    float scale;            /* less 1 */
    float turn;             /* radians, from x toward y: clockwise in a picture whose rows go down */
    float shift_x, shift_y; /* pixels */
};

/* Bytes of the samples kept of a width x height picture, 32-byte aligned, or 0 when the size is not supported. */
unsigned int FM_FocusAlign_bytes(unsigned int width, unsigned int height);

/* Keep what fitting needs of a packed Y0 Y1 Cb Cr picture, 4-byte aligned and `pitch` bytes between rows; 0 when the crew
 * did not finish. */
int FM_FocusAlign_sample(void *samples, unsigned int width, unsigned int height, const unsigned char *pixels,
                         unsigned int pitch, const struct FM_RowCrew *crew);

/* Fit two pictures of the same size, starting from `expected`'s scale and turn, the neighbors' before or zeros. Returns 0
 * when they do not fit: too little detail, more than 0.5 % apart in scale, or moved by more than about 24 pixels
 * at the border; -1 when the crew did not finish. The crew's shared memory is the second one's working memory,
 * FM_FocusAlign_work; it only reads the rest of both samples. */
int FM_FocusAlign_fit(const void *first, void *second, const struct FM_FocusAlign *expected, struct FM_FocusAlign *fit,
                      const struct FM_RowCrew *crew);

/* The working memory of `samples` that fitting writes: whole 32-byte lines from the start returned, `*bytes` long. */
void *FM_FocusAlign_work(void *samples, unsigned int *bytes);

/* Where what is at x about the center of the farthest shot is in another: matrix * x + shift. */
struct FM_FocusAlignMap {
    float xx, xy, yx, yy; /* source x = xx * x + xy * y + shift_x; source y = yx * x + yy * y + shift_y */
    float shift_x, shift_y;
};
#define FM_FOCUS_ALIGN_SAME ((struct FM_FocusAlignMap){1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f})

/* The map of the next shot, which `fit` relates to this one's. */
struct FM_FocusAlignMap FM_FocusAlign_follow(const struct FM_FocusAlignMap *map, const struct FM_FocusAlign *fit);

/* The map's largest distance from a scale about the center alone, at the picture's corners, in pixels. */
float FM_FocusAlign_moved(const struct FM_FocusAlignMap *map, unsigned int width, unsigned int height);

/* Pixels at each side of the warped picture, a multiple of 16, whose source lies outside the shot: a warp copies its
 * nearest edge pixels there. */
unsigned int FM_FocusAlign_border(const struct FM_FocusAlignMap *map, unsigned int width, unsigned int height);

/* Resample a packed Y0 Y1 Cb Cr shot of width x height (even), `pitch` bytes between rows, onto the farthest one's places,
 * bilinearly. Integer code: either core may take rows. 0 when the crew did not finish. */
int FM_FocusAlign_warp(const struct FM_FocusAlignMap *map, const unsigned char *source, unsigned char *output,
                       unsigned int width, unsigned int height, unsigned int pitch, const struct FM_RowCrew *crew);

/* The warp after the resize engine scaled the shot by `scale` about the center (source = center + d * scale), as two
 * shears: each row moved along itself, then each column. A shear moves pixel x of row y by
 * base + (across * x + down * y) / 256, in 1/65536 pixel: the row shear the same for `words` words at a time, the column
 * shear each word by its own pixel pair. */
struct FM_FocusAlignShear {
    int base, across, down;
    unsigned int words;
};
struct FM_FocusAlignShears {
    struct FM_FocusAlignShear rows, columns;
};
struct FM_FocusAlignShears FM_FocusAlign_shears(const struct FM_FocusAlignMap *map, float scale, unsigned int width,
                                                unsigned int height);

/* One shear of a packed Y0 Y1 Cb Cr picture into another of the same layout, bilinearly, the chroma by half as many samples;
 * an edge pixel stands for what lies beyond it. Integer code: either core may take rows. 0 when the crew did not finish. */
int FM_FocusAlign_shiftRows(const struct FM_FocusAlignShear *shear, const unsigned char *source, unsigned char *output,
                            unsigned int width, unsigned int height, unsigned int pitch, const struct FM_RowCrew *crew);
int FM_FocusAlign_shiftColumns(const struct FM_FocusAlignShear *shear, const unsigned char *source, unsigned char *output,
                               unsigned int width, unsigned int height, unsigned int pitch, const struct FM_RowCrew *crew);

/* Both shears at once, into another picture: the same pixels as shiftRows then shiftColumns, with the picture read once and
 * written once. `ring` is FM_FOCUS_ALIGN_RING_BYTES of the crew's shared memory, 32-byte aligned. -1, with nothing
 * written, when the column shear turns too far for the ring: then do the two. */
#define FM_FOCUS_ALIGN_RING_BYTES 16384u
int FM_FocusAlign_shear(const struct FM_FocusAlignShears *shears, const unsigned char *source, unsigned char *output,
                        unsigned char *ring, unsigned int width, unsigned int height, unsigned int pitch,
                        const struct FM_RowCrew *crew);

#endif

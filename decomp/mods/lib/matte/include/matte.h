#ifndef MATTE_H
#define MATTE_H

/* Canvas geometry and packed raster values for a solid matte around a still.
 * The mechanism is camera-independent: the caller supplies the target's
 * alignment and size limits. */

struct matte_ratio {
    unsigned short width, height;
};

enum matte_size_kind {
    MATTE_SIZE_PIXELS,
    MATTE_SIZE_PERCENT,
};

struct matte_size {
    enum matte_size_kind kind;
    unsigned int value;             /* pixels, or percent of the larger source side */
};

struct matte_limits {
    unsigned int width_alignment, height_alignment;
    unsigned int maximum_width, maximum_height;
    unsigned int maximum_pixels;
    unsigned int maximum_bytes;
};

struct matte_geometry {
    unsigned int width, height, stride, bytes;
    unsigned int left, top, right, bottom;
    unsigned int source_width, source_height;
    /* The photograph's destination inside the inset. It equals the source
     * unless a fit shrank the canvas. */
    unsigned int content_width, content_height;
};

/* RGB in display order. `black` and `white` are the fixed presets; a caller
 * may pass any RGB so an HSL picker can use the same renderer. */
struct matte_rgb { unsigned char red, green, blue; };

/* Normalize a positive ratio. 0 for a zero or unrepresentable side. */
int matte_ratio_normalize(struct matte_ratio *ratio);
int matte_ratio_equal(struct matte_ratio first, struct matte_ratio second);

/* Compute the smallest aligned output canvas whose centered source has at
 * least the requested border on every side. A null ratio requests equal
 * borders. fit_pixels 0 leaves the source at its size and refuses a canvas
 * past the limits; a nonzero fit_pixels is the most canvas pixels the shot
 * may save, so the whole layout shrinks by one factor until it fits, keeping
 * the border proportions. The source must fit inside the target limits
 * before matte is applied. Every arithmetic result is checked for overflow. */
int matte_geometry_compute(unsigned int source_width, unsigned int source_height,
                           struct matte_size size, const struct matte_ratio *ratio,
                           unsigned int fit_pixels,
                           const struct matte_limits *limits,
                           struct matte_geometry *out);

/* Full-range BT.601 Y0 Y1 Cb Cr, with the chroma shared by the pair (the
 * left pixel's value, as the X70 encoder plane does). */
unsigned int matte_packed_word(struct matte_rgb color);

/* Fill `rows` rows (stride bytes apart, `height` source pixels each) and
 * return the packed word written. The stride must be even. */
unsigned int matte_fill(unsigned char *destination, unsigned int stride,
                        unsigned int height, struct matte_rgb color);

#endif

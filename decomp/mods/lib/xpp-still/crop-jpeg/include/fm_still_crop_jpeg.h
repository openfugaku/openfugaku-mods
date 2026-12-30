#ifndef FM_STILL_CROP_JPEG_H
#define FM_STILL_CROP_JPEG_H

#include <stdint.h>

struct FM_StillJpegCanvas {
    unsigned int width, height, pitch_words;
};

struct FM_StillJpegRectangle {
    unsigned int left, top, width, height;
};

typedef unsigned int FM_StillJpegEncode(void *request, const uint32_t *pixels);

/* Pack the source's input rectangle into the destination canvas' output
 * rectangle, filling the rest with a whole fill pair. */
void FM_Still_packCrop(const uint32_t *source, uint32_t *destination,
    const struct FM_StillJpegCanvas *canvas, uint32_t fill,
    const struct FM_StillJpegRectangle *input, const struct FM_StillJpegRectangle *output);

/* Source and scratch are disjoint packed 4:2:2 canvases with the same layout.
 * Rectangles are nonempty, within the canvas, and horizontally pair-aligned.
 * Canvas width is even. Width and height fit in 16 bits. Pitch is at least
 * half the width in 32-bit words. The caller supplies a packed fill pair and
 * scratch valid through the synchronous encode.
 * The encoder receives scratch after the resize and supplies the return value. */
unsigned int FM_Still_cropResizeJpeg(const uint32_t *source, uint32_t *scratch,
    const struct FM_StillJpegCanvas *canvas, uint32_t fill,
    const struct FM_StillJpegRectangle *input, const struct FM_StillJpegRectangle *output,
    FM_StillJpegEncode *encode, void *request);

#endif

#ifndef FM_CROP_WINDOW_H
#define FM_CROP_WINDOW_H

/* Row helpers around FM_crop_reduce_rows (fm_crop_rows.h) for a window of
 * packed 4:2:2 pixels. `pitch` counts pixels per plane row; a pixel is two
 * bytes. */

/* The height of a window of `height` rows after a factor in hundredths:
 * the nearest row, rounded to the encoder's steps of 8 rows when
 * `align_mcu` is set. 0 when `ratio` is 0 or the result would not be
 * shorter. */
static inline unsigned int FM_crop_reduced_height(unsigned int height, unsigned int ratio,
                                                  int align_mcu)
{
    unsigned int result;
    if (!ratio)
        return 0;
    result = (height * 100u + ratio / 2u) / ratio;
    if (align_mcu)
        result = (result + 4u) & ~7u;
    if (!result || result >= height)
        return 0;
    return result;
}

/* Moves `height` rows of the window at x from row source_y to row
 * destination_y, copying in the direction that never overwrites a row
 * still to be read. */
static inline void FM_crop_move_rows(unsigned char *plane, unsigned int pitch, unsigned int x,
                                     unsigned int source_y, unsigned int destination_y,
                                     unsigned int width, unsigned int height)
{
    unsigned int stride = pitch * 2u, row_bytes = width * 2u, row, byte;
    if (destination_y > source_y) {
        for (row = height; row > 0; --row)
            for (byte = 0; byte < row_bytes; ++byte)
                plane[(destination_y + row - 1u) * stride + x * 2u + byte] =
                    plane[(source_y + row - 1u) * stride + x * 2u + byte];
    } else if (destination_y < source_y) {
        for (row = 0; row < height; ++row)
            for (byte = 0; byte < row_bytes; ++byte)
                plane[(destination_y + row) * stride + x * 2u + byte] =
                    plane[(source_y + row) * stride + x * 2u + byte];
    }
}

/* Blanks a frame of frame_width x frame_height pixels outside the window
 * (x, y, width, height): luma 0 and neutral chroma 128, a pixel pair at a
 * time. `order` is the plane's byte order: the offsets of Y0, Y1, Cb and
 * Cr inside a 4-byte pair as Y0 | Y1 << 8 | Cb << 16 | Cr << 24. */
static inline void FM_crop_clear_bars(unsigned char *plane, unsigned int pitch,
                                      unsigned int frame_width, unsigned int frame_height,
                                      unsigned int x, unsigned int y,
                                      unsigned int width, unsigned int height,
                                      unsigned int order)
{
    unsigned int row, column, byte;
    unsigned int offset[4] = {order & 0xffu, order >> 8 & 0xffu, order >> 16 & 0xffu,
                              order >> 24 & 0xffu};
    for (row = 0; row < frame_height; ++row) {
        unsigned char *pixels = plane + row * pitch * 2u;
        for (column = 0; column < frame_width; column += 2u) {
            if (row >= y && row < y + height && column >= x && column + 2u <= x + width)
                continue;
            for (byte = 0; byte < 4u; ++byte)
                pixels[column * 2u + offset[byte]] = byte < 2u ? 0 : 128;
        }
    }
}

#endif

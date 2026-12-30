#ifndef FOCAL_SOFTWARE_ROWS_H
#define FOCAL_SOFTWARE_ROWS_H

#include "../../software-renderer/include/focal_software_drawer.h"

/* The software drawer's frame (Focal_Software_draw) for rows
 * [first_row, first_row + rows) of it only: `pixels` holds width by rows
 * tightly packed, straight RGBA8 pixels, and strips stacked in row order
 * equal the whole frame byte for byte. For a display painted strip by strip
 * from one small buffer. A frame is at most 32767 rows. `clear` is a color
 * in RGBA byte order or NULL for transparent. A custom command that has a
 * software drawer draws a whole frame only: with it, rows other than the
 * frame's first return -4. */
int Focal_Software_drawRows(const struct Focal_LayerGL *batch,
                            const struct x70_glyphs *glyphs,
                            const struct x70_vector_atlases *vectors,
                            Focal_VectorPixels vector_pixels,
                            unsigned char *pixels, int width, int first_row, int rows,
                            const unsigned char clear[4]);

#endif

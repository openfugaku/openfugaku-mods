#ifndef FM_OSD_SURFACE_H
#define FM_OSD_SURFACE_H

/* A finished OSD frame a painter writes straight into: straight-alpha
 * 32-bit A,B,G,R words, `pitch` words per row, `width` by `height` of them
 * visible. The painter keeps no pixels of its own, so it has nothing to
 * borrow and nothing that can be refused. */
struct FM_OsdSurface {
    unsigned int *pixels;
    unsigned int width, height, pitch;
};

enum { FM_OSD_SURFACE_MAX_SIDE = 8192 };

/* Nonzero when the frame can be written: it has pixels, a nonzero size no
 * larger than FM_OSD_SURFACE_MAX_SIDE, and rows at least `width` long. Every
 * write below does nothing on a frame that fails this. */
int FM_OsdSurface_valid(const struct FM_OsdSurface *surface);

/* Fill a rectangle. The part outside the frame is not written. */
void FM_OsdSurface_fill(const struct FM_OsdSurface *surface, int x, int y,
                        unsigned int width, unsigned int height, unsigned int color);

/* One row of 1-bit cells, `scale` pixels square each, the cell at `x` taken
 * from bit `count - 1` of `bits` and the last from bit 0. Only set cells are
 * written, so the row keeps what is beneath its clear cells. */
void FM_OsdSurface_cells(const struct FM_OsdSurface *surface, int x, int y, unsigned int bits,
                         unsigned int count, unsigned int scale, unsigned int color);

#endif

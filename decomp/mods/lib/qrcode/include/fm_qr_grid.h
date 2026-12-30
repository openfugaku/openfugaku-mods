#ifndef FM_QR_GRID_H
#define FM_QR_GRID_H

#include <stdint.h>

enum { FM_QR_QUIET_MODULES = 4 };

/* Rasterize one A,B,G,R word per module, including the quiet zone.
 * The destination contains (qr[0] + 2 * FM_QR_QUIET_MODULES)^2 words. */
void FM_QrGrid_pixels(const uint8_t *qr, uint32_t *pixels);

struct FM_QrGrid {
    int x, y;    /* Module origin, relative to the available rectangle. */
    int side;    /* Pixel width and height of the modules. */
    int scale;   /* Integer pixels per module. */
};

/* Fit and center a square grid, with quiet modules reserved on every side.
 * A zero scale means the grid does not fit. */
static inline struct FM_QrGrid FM_QrGrid_fit(int modules, int width, int height, int quiet)
{
    int limit = width < height ? width : height;
    int scale = modules > 0 ? limit / (modules + 2 * quiet) : 0;
    int side = modules * scale;
    return (struct FM_QrGrid){(width - side) / 2, (height - side) / 2, side, scale};
}

static inline int FM_QrGrid_size(const uint8_t *qr)
{
    return qr[0];
}

/* Nayuki's packed bitmap stores the size byte followed by row-major modules,
 * least-significant bit first. A caller with an encoded bitmap can render it
 * without keeping the QR encoder in memory. Coordinates must be in bounds. */
static inline int FM_QrGrid_dark(const uint8_t *qr, int x, int y)
{
    int bit = y * FM_QrGrid_size(qr) + x;
    return (qr[1 + (bit >> 3)] >> (bit & 7)) & 1;
}

static inline int FM_QrGrid_runEnd(const uint8_t *qr, int x, int y)
{
    int size = FM_QrGrid_size(qr);
    int dark = FM_QrGrid_dark(qr, x++, y);
    while (x < size && FM_QrGrid_dark(qr, x, y) == dark) ++x;
    return x;
}

#endif

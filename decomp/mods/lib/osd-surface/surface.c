#include "fm_osd_surface.h"

int FM_OsdSurface_valid(const struct FM_OsdSurface *surface)
{
    return surface && surface->pixels && surface->width && surface->height &&
        surface->width <= FM_OSD_SURFACE_MAX_SIDE && surface->height <= FM_OSD_SURFACE_MAX_SIDE &&
        surface->pitch >= surface->width;
}

void FM_OsdSurface_fill(const struct FM_OsdSurface *surface, int x, int y,
                        unsigned int width, unsigned int height, unsigned int color)
{
    unsigned int left, top, right, bottom, row, column;
    if (!FM_OsdSurface_valid(surface) || !width || !height) return;
    if (width > FM_OSD_SURFACE_MAX_SIDE) width = FM_OSD_SURFACE_MAX_SIDE;
    if (height > FM_OSD_SURFACE_MAX_SIDE) height = FM_OSD_SURFACE_MAX_SIDE;
    /* Clip in signed arithmetic: both sums stay far inside an int. */
    if (x >= (int)surface->width || y >= (int)surface->height ||
        x < -(int)FM_OSD_SURFACE_MAX_SIDE || y < -(int)FM_OSD_SURFACE_MAX_SIDE ||
        x + (int)width <= 0 || y + (int)height <= 0) return;
    left = x < 0 ? 0 : (unsigned int)x;
    top = y < 0 ? 0 : (unsigned int)y;
    right = (unsigned int)(x + (int)width);
    bottom = (unsigned int)(y + (int)height);
    if (right > surface->width) right = surface->width;
    if (bottom > surface->height) bottom = surface->height;
    for (row = top; row < bottom; row++) {
        unsigned int *line = surface->pixels + row * surface->pitch;
        for (column = left; column < right; column++) line[column] = color;
    }
}

void FM_OsdSurface_cells(const struct FM_OsdSurface *surface, int x, int y, unsigned int bits,
                         unsigned int count, unsigned int scale, unsigned int color)
{
    unsigned int cell;
    if (!scale || scale > FM_OSD_SURFACE_MAX_SIDE || count > 32) return;
    for (cell = 0; cell < count; cell++) {
        unsigned int run = cell;
        if (!(bits & (1u << (count - 1 - cell)))) continue;
        /* One fill for each run of set cells. */
        while (run + 1 < count && (bits & (1u << (count - 2 - run)))) run++;
        FM_OsdSurface_fill(surface, x + (int)(cell * scale), y, (run - cell + 1) * scale, scale, color);
        cell = run;
    }
}

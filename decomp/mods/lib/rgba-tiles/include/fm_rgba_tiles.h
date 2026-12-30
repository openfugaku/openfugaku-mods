#ifndef FM_RGBA_TILES_H
#define FM_RGBA_TILES_H

typedef struct {
    unsigned char *cpu;
    unsigned int width, height, bpp, layout;
} FM_TileSurface;

enum { FM_TILES_INVALID = -9 };

/* Resolve a damaged rectangle of a mapped surface in place. */
void FM_Tiles_resolve(const FM_TileSurface *backing, unsigned int view_height,
                      unsigned int left, unsigned int top, unsigned int right, unsigned int bottom);

/* Validate the quadrant permutation before copying a rectangle to top-down RGBA. */
int FM_Tiles_copy(const unsigned int lookup[16], const FM_TileSurface *backing,
                  unsigned int x, unsigned int y, unsigned int width, unsigned int height,
                  unsigned char *dst, unsigned int dst_stride);
#endif

#ifndef FM_ASPECT_ARTWORK_H
#define FM_ASPECT_ARTWORK_H

/* The pictures of the two added aspects, by surface; within a surface the order
 * is L 65:24, L 7:6, M 65:24, M 7:6, S 65:24, S 7:6 (the function list has just
 * 65:24 and 7:6). Each is a GVFF vector of the surface's cell size. */
enum FM_AspectArtworkSurface {
    FM_ASPECT_ARTWORK_FN,    /* function list ASPECT RATIO, 36 x 36 */
    FM_ASPECT_ARTWORK_POPUP, /* function list IMAGE SIZE, 72 x 36 */
    FM_ASPECT_ARTWORK_TILE,  /* Q menu IMAGE SIZE tile, 80 x 48 */
    FM_ASPECT_ARTWORK_VALUE, /* menu IMAGE SIZE row value, 150 x 42 */
    FM_ASPECT_ARTWORK_SURFACES
};

struct FM_AspectArtwork {
    unsigned short width, height;
    unsigned int count;
    const unsigned char *const *blobs;
};

const struct FM_AspectArtwork *FM_AspectArtwork_surface(enum FM_AspectArtworkSurface surface);

#endif

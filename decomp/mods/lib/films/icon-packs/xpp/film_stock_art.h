/* X100F 2.12 STOCK artwork for Neutral and LEICA X, cut on the camera from its own
 * MONOCHROME templates (stock_art.py plans the cut, stock_art.c replays it).
 */
#ifndef FILM_STOCK_ART_H
#define FILM_STOCK_ART_H

#define FILM_STOCK_ART_COUNT 6      /* neutral picker, Q, value strip; leica-x picker, Q, value strip */
#define FILM_STOCK_ART_PATHS 4      /* ink paths after the background, at most */
#define FILM_STOCK_ART_DROPS 8

/* One of our letter subpaths: the template path (after the background) it joins and its
 * points, x/y in 1/64 units, y down, already wound for that path. */
struct film_stock_ring {
    unsigned char path, points;
    const short *xy;
};
struct film_stock_shape { unsigned short subpaths, segments; };
struct film_stock_drop { unsigned char path, subpath; };
struct film_stock_art {
    unsigned int template_id;                       /* the stock icon the art is cut from */
    unsigned char paths;                            /* its ink paths, as planned */
    struct film_stock_shape shape[FILM_STOCK_ART_PATHS];
    unsigned char drops;                            /* the old letters' subpaths */
    struct film_stock_drop drop[FILM_STOCK_ART_DROPS];
    unsigned short ring, rings;                     /* our letters in film_stock_rings */
};
extern const struct film_stock_art film_stock_art[FILM_STOCK_ART_COUNT];
extern const struct film_stock_ring film_stock_rings[];

/* Size of the cut icon, or 0 when the template is not the planned one. */
unsigned int film_stock_art_size(const struct film_stock_art *art, const unsigned char *template_blob);
/* Writes the cut icon (film_stock_art_size bytes) and returns its size. */
unsigned int film_stock_art_build(unsigned char *out, const struct film_stock_art *art,
                                  const unsigned char *template_blob);

#endif

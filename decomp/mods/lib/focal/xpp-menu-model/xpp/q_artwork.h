#ifndef XPP_Q_ARTWORK_H
#define XPP_Q_ARTWORK_H

/* Stock artwork as Q draws it: measured once, and known by ID once a tile or
 * value used it (q_artwork.c). UI task. */

/* Which painted columns `left` and `ink` cover. */
enum FM_XppQInk {
    FM_XPP_Q_INK_ALL,       /* every path but the bounds plate */
    FM_XPP_Q_INK_LAST_GROUP /* the rightmost run of paths (ISO AUTO's box) */
};

struct FM_XppQArtwork {
    unsigned int id;
    unsigned short height, width;
    unsigned short left, ink; /* both 0 when the columns cannot be read */
    unsigned char kind;       /* enum FM_XppQInk */
    unsigned char drawable;   /* Focal can size and read it at `height` */
};

/* Artwork `id` at `height`. Valid until the next call. */
const struct FM_XppQArtwork *FM_XppQ_measure(unsigned int id, unsigned int height,
                                             enum FM_XppQInk ink);
/* Q draws `id`: Focalized_qArtwork answers for it from now on. */
void FM_XppQ_recordArtwork(unsigned int id);

/* q.c: the parse a measurement keeps. */
int FM_XppQ_artworkInkOf(unsigned int id, unsigned int width, enum FM_XppQInk which,
                         unsigned int *left, unsigned int *ink);

#endif

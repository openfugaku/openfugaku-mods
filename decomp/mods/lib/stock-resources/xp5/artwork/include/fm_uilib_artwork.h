#ifndef FM_UILIB_ARTWORK_H
#define FM_UILIB_ARTWORK_H

#include <stdint.h>

/* One picture as stock's artwork catalog describes it: a row of 16 bytes. Kind
 * 1 is a GVFF vector blob, kind 2 a bitmap. The data must stay valid for the
 * life of the image. */
struct FM_UilibArtwork {
    uint16_t width, height;
    uint32_t kind;
    const void *data;
};

/* Read the row of a stock picture id (0xff000000 plus its number). Returns zero
 * for an id outside the catalog. */
int FM_UilibArtwork_stock(unsigned int id, struct FM_UilibArtwork *out);

/* Make a stock id show `picture`, writing its catalog row in place (the catalog
 * may be read-only memory: the page is opened for the write and closed). The
 * caller names an id no stock screen refers to. Returns one when the row now
 * holds the picture, zero for an id outside the catalog or memory that cannot
 * be opened. */
int FM_UilibArtwork_replace(unsigned int id, const struct FM_UilibArtwork *picture);

#endif

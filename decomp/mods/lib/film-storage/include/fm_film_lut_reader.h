#ifndef FM_FILM_LUT_READER_H
#define FM_FILM_LUT_READER_H

#include "fm_card_film_lut.h"
#include "fm_film_records.h"

struct FM_CardioJob;
struct FM_FilmLutRead {
    void *base;
    struct FM_FilmLutBlob *blob;
    unsigned int epoch;
};

/* start: 1 submitted, 0 busy, -1 no memory. finish: 1 published,
 * 0 retry after ownership clears, -1 invalid. discard: 1 released, 0 retry. */
int FM_FilmLutRead_start(struct FM_FilmLutRead *, struct FM_CardioJob *,
                         const char *folder, const char *name);
int FM_FilmLutRead_finish(struct FM_FilmLutRead *, const struct FM_CardioJob *,
                          unsigned int id, unsigned int recipe_crc);
unsigned int FM_FilmLutRead_nodesCrc(unsigned int id);
int FM_FilmLutRead_discard(struct FM_FilmLutRead *);

/* The one read of films/files, and forgetting a table: fm_film_records.h. */

#endif

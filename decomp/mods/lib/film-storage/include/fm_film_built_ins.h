#ifndef FM_FILM_BUILT_INS_H
#define FM_FILM_BUILT_INS_H

#include "film_sims.h"

/* The registered built-in films (fm_film_records.h), as copy sources of the editor. */
#define FM_FILM_BUILT_INS 2
struct FM_FilmBuiltIns {
    unsigned int count;
    struct film_user films[FM_FILM_BUILT_INS];
};
extern struct FM_FilmBuiltIns FM_filmBuiltIns;
/* Merge the built-ins into film_users.films[0, count) (distinct IDs) and sort
 * by ID; returns the new count. */
unsigned int FM_FilmRecords_mergeBuiltIns(unsigned int count);

#endif

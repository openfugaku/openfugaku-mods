#ifndef FM_FILMS_REGISTRY_H
#define FM_FILMS_REGISTRY_H

#include "fm_films.h"

struct FM_FilmIds { unsigned int words[FM_FILMS_ID_LIMIT / 32]; };     /* bit n: film n */

/* The registry's list and hidden set, one named object for tests and walkthroughs to read. */
struct FM_FilmsList {
    struct FM_FilmIds hidden;                       /* follows starts_hidden until the user chooses */
    struct FM_FilmIds starts_hidden;
    volatile unsigned int count;
    unsigned char films[FM_FILMS_CAPACITY];         /* the installed films, in picker order */
    bool suspended;                                 /* hiding is */
};
extern struct FM_FilmsList FM_Films_list;

/* Whether the installed list holds a film. */
bool FM_Films_listed(FM_FilmId film);

#endif

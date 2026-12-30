#ifndef FM_FILM_LOOK_XPP_H
#define FM_FILM_LOOK_XPP_H

#include <stdbool.h>
#include "../film_xt20.h"

#define FM_FILM_LOOK_HAS_PREPARED 1

/* X-Processor Pro: what the profile builders' results are replaced with. */
struct FM_FilmLook {
    struct xt20_film_recipe recipe;
    unsigned char active;        /* 1 + the place among the body's own films, 0xff for any other: film_sims_active */
    bool prepared;         /* prepared outside the camera with its own tables; tone steps leave it alone */
    unsigned int fingerprint;  /* names a prepared look's tables, 0 for none */
};

#endif

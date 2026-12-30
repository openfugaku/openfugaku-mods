#ifndef FM_FILM_LOOK_XP4_H
#define FM_FILM_LOOK_XP4_H

#include <stdint.h>
#include "../film_xt3.h"

/* X-Processor 4: what the profile builders' results are replaced with. */
struct FM_FilmLook {
    struct xt3_film_recipe recipe;
    uint8_t active;    /* 1 + the place among the body's own films, 0xff for any other: film_sims_active */
    int8_t lut_row;    /* the LUT film row, meaningful while active is 0xff */
};

#endif

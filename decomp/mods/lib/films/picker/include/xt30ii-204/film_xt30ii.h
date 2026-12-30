#ifndef FILM_XT30II_H
#define FILM_XT30II_H

#include "film_xe4.h"

#define XT30II_FILM_COUNT 3
#define XT30II_FILM_CARDS 10        /* SD card films (FUJIMOD/FILMS): rows hidden (picker/xpp/no_cards.c) */

/* films.generated.c: from X-T30 II stock color calibration and X100VI film inputs. */
extern const struct xe4_film_recipe xt30ii_film_recipes[XT30II_FILM_COUNT];

#endif

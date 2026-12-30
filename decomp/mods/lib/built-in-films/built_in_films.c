#include "fm_built_in_films.h"
#include "fm_film_lists.h"
#include "fm_built_in_film_lists.h"

void FM_BuiltInFilms_start(void) { film_register_builtin(); }

void FM_BuiltInFilms_offer(bool offered) { film_offer_builtin(offered); }

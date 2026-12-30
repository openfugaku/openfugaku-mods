#ifndef FM_FILM_SOURCES_H
#define FM_FILM_SOURCES_H

#include "film_sims.h"
#include "fm_film_built_ins.h"

/* Copy sources of a film editor: film_sources, then the built-in documents
 * (LEICA X) in registration order. */
#define FM_FILM_SOURCES (FILM_SOURCE_COUNT + FM_FILM_BUILT_INS)
int FM_FilmSources_count(void);
const struct film_recipe *FM_FilmSources_recipe(int source);
/* The source whose group (fm_film_edit.h) this recipe has, or -1: edited. */
int FM_FilmSources_ofGroup(const struct film_recipe *recipe, int group);

#endif

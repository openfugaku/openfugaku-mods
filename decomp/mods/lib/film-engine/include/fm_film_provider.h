#ifndef FM_FILM_PROVIDER_H
#define FM_FILM_PROVIDER_H

#include "fm_film_engine.h"
#include "fm_film_contribution.h"

/* What the shared part answers a generation's provider. */

/* The film and look of a development, a preview included. Without a source
 * every film is the camera's own. */
FM_FilmAnswer FM_FilmEngine_ask(const FM_FilmDevelopment *, FM_FilmId *film, FM_FilmLook *look);
/* The movie film for the camera's stored value; false leaves the camera's. */
bool FM_FilmEngine_askMovie(unsigned int stored, FM_FilmId *film);
bool FM_FilmEngine_hasMovieSource(void);
bool FM_FilmEngine_developsConcurrently(void);
/* Hand one stage to its contributions. */
void FM_FilmEngine_edit(FM_FilmStage, const FM_FilmStageEdit *);

#endif

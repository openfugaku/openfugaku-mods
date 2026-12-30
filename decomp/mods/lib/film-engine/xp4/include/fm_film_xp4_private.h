#ifndef FM_FILM_XP4_PRIVATE_H
#define FM_FILM_XP4_PRIVATE_H

#include "../../include/fm_film_provider.h"
#include "fm_film_xp4.h"

/* movie, or no-movie. */
bool FM_FilmXp4_inMovie(void);
/* raw-conversion, or no-raw-conversion: whether the profile build that returns to `caller` develops the open RAW
 * CONVERSION. */
bool FM_FilmXp4_isConversion(unsigned int caller);

/* The engine's copy of the look of a build whose stored film is `stored`, or 0 for the camera's own. *film is the
 * film. The copy stays as it is until its film is asked for again, or until FM_FILM_XP4_COPIES other films were:
 * builds that overlap share it. */
#define FM_FILM_XP4_COPIES 4
const FM_FilmLook *FM_FilmXp4_look(unsigned int stored, FM_FilmPurpose purpose, FM_FilmId *film);
/* The same for the profile build that returns to `caller`: live view's film, or the open RAW CONVERSION's. */
const FM_FilmLook *FM_FilmXp4_profileLook(unsigned int stored, unsigned int caller, FM_FilmId *film);
/* The same for frame `ordinal` of a film bracket. */
const FM_FilmLook *FM_FilmXp4_bracketLook(unsigned int stored, unsigned int ordinal, FM_FilmId *film);

#endif

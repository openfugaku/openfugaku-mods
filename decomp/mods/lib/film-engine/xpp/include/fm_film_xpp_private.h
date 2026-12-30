#ifndef FM_FILM_XPP_PRIVATE_H
#define FM_FILM_XPP_PRIVATE_H

#include "../../include/fm_film_provider.h"
#include "fm_film_xpp.h"

/* movie, or no-movie. */
bool FM_FilmXpp_inMovie(void);
/* raw-conversion, or no-raw-conversion: whether the slot call that returns to `caller` builds a RAW CONVERSION. */
bool FM_FilmXpp_isConversion(unsigned int caller);
bool FM_FilmXpp_convertsRaw(void);
bool FM_FilmXpp_rebuildsLive(void);
/* live-grade, or no-live-grade: whether live view builds from `profile` (false where that profile is not known), and
 * the grade its build takes, or 0. */
bool FM_FilmXpp_isLiveProfile(const unsigned char *profile);
const struct FM_FilmGrade *FM_FilmXpp_liveGrade(const unsigned char *profile);

/* processing.c: the conversion's film changed; a request not yet built is dropped. */
void FM_FilmXpp_conversionChanged(void);
/* slot.c: what live view develops for the camera's stored film, the movie film in movie mode. */
FM_FilmDevelopment FM_FilmXpp_liveDevelopment(unsigned int stored);
/* From the slot hook (slot.c). */
int FM_FilmXpp_selectSlot(unsigned int *args, FM_FilmPurpose purpose);
unsigned int FM_FilmXpp_stockSlot(unsigned int slot, unsigned int stored);

#endif

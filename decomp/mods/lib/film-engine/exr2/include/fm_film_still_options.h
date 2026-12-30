#ifndef FM_FILM_STILL_OPTIONS_H
#define FM_FILM_STILL_OPTIONS_H

#include <stdbool.h>

/* Whose film stage is being built. A still develops with the film's still look; live view and movies take its live
 * view look. Stock builds both with one routine, record_stage_submit_primary_request_helper_3, so the caller
 * decides (still_options.c). */

/* Whether OPTIONS are the ones a still is being developed with right now. */
bool FM_FilmExr2_developsStill(const void *options);

/* develop.c: copy the look the still of OPTIONS develops with, before its first builder runs. */
void FM_FilmExr2_takeStillLook(const void *options);

#endif

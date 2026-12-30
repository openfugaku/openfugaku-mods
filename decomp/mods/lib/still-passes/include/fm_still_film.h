#ifndef FM_STILL_FILM_H
#define FM_STILL_FILM_H

#include <stdbool.h>
#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"

/* What a picture's film stage left for the passes after it, asked of whoever
 * keeps the record of its development. */
typedef struct {
    bool recorded;       /* the picture was developed with `film`, and a stage that left
                          * one of the two below is known */
    uint32_t film;       /* the film chosen for it (lib/films), FM_STILL_NO_FILM when unknown */
    bool gray;           /* every chroma code is 128 */
    bool working_codes;  /* the codes are Adobe RGB working codes, not sRGB */
} FM_StillFilm;
#define FM_STILL_NO_FILM UINT32_MAX

/* The film of a picture, in its latch. A shot of NULL asks between pictures
 * for the film in use: the last development's, or on some cameras the one the
 * next picture will take. Only `film` is answered then. */
FM_StillFilm FM_StillFilmOf(const FM_StillShot *shot);

struct FM_StillFilmAsked { const FM_StillShot *shot; FM_StillFilm *film; };
FM_EVENT(FM_StillFilmAsked, FM_EVENT_TASK, "still pass latch, or the UI task", 0, 0);

/* A film's name as it is printed, NULL when nothing here knows it. */
const char *FM_StillFilmName(uint32_t film);

struct FM_StillFilmNameAsked { uint32_t film; const char **name; };
FM_EVENT(FM_StillFilmNameAsked, FM_EVENT_TASK, "still pass latch", 0, 0);

#endif

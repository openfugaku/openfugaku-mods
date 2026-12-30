#ifndef FM_FILM_QUERIES_H
#define FM_FILM_QUERIES_H

#include <stdbool.h>
#include "fm_event.h"
#include "fm_film_engine.h"

/* A prepared LUT develops in place of the chosen film: its film id, asked for every build. */
struct FM_LutFilmAsked { unsigned int stored; bool still; FM_FilmId *film; bool *answered; };
FM_EVENT(FM_LutFilmAsked, FM_EVENT_TASK, "film choice and still profile tasks", 0, 0);

/* A film that develops the open RAW CONVERSION in place of the session's own (FM_FilmConversion_film). */
struct FM_FilmConversionAsked { FM_FilmId *film; bool *answered; };
FM_EVENT(FM_FilmConversionAsked, FM_EVENT_TASK, "still profile task", 0, 0);

#endif

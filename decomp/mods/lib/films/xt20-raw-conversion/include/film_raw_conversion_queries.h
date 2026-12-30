#ifndef FILM_RAW_CONVERSION_QUERIES_H
#define FILM_RAW_CONVERSION_QUERIES_H

#include <stdbool.h>
#include "fm_event.h"
#include "fm_film_engine.h"

/* The live LUT engine has the prepared LUT a RAF was shot with, by its fingerprint: its film id. */
struct FM_LutConversionFilmAsked { unsigned int fingerprint; FM_FilmId *film; bool *answered; };
FM_EVENT(FM_LutConversionFilmAsked, FM_EVENT_TASK, "raw conversion film lookup task", 0, 0);

#endif

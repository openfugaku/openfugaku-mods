#ifndef FM_FILM_TABLES_EVENTS_H
#define FM_FILM_TABLES_EVENTS_H

#include "fm_event.h"

/* The selected film or the built table changed; a live-effects composer may
 * schedule its rebuild work. */
struct FM_FilmTableLiveChanged {
    int film;
    unsigned int color;
};
FM_EVENT(FM_FilmTableLiveChanged, FM_EVENT_TASK,
         "still film table work and film profile build tasks", FM_EVENT_MAY_SCHEDULE, 0);

#endif

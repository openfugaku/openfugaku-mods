#ifndef FM_INPUT_MOVIE_H
#define FM_INPUT_MOVIE_H

#include "fm_event.h"

/* The movie button's action, whichever button it is assigned to: it skips the
 * key filters. Set *taken to keep it from stock. */
struct FM_MovieActionAsked { unsigned int phase; int *taken; };
FM_EVENT(FM_MovieActionAsked, FM_EVENT_TASK, "UI task", 0, 0);

#endif

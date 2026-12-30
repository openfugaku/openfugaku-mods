#ifndef FM_MOVIE_METADATA_H
#define FM_MOVIE_METADATA_H

#include <stdbool.h>
#include "fm_event.h"

/* The camera writes the MakerNote of a movie it records. A subscriber whose
 * recording is F-Log sets *f_log, and the note says so
 * (VideoRecordingMode, as Fujifilm's F-Log bodies write it). Bodies whose
 * part writes no movie MakerNote never ask. */
struct FM_MovieRecordingQuery { bool *f_log; };
FM_EVENT(FM_MovieRecordingQuery, FM_EVENT_TASK, "movie header writer", 0, 0);

#endif

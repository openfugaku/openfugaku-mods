#ifndef FM_DEVELOPMENT_MOVIE_LOG_H
#define FM_DEVELOPMENT_MOVIE_LOG_H

#include <stdbool.h>

/* FM_DEVELOPMENT_MOVIE_LOG: 1 where the body can develop movies as F-Log. A feature leaves its
 * controls out of the build where it is 0. */
#include <target/fm_development_movie_log_facts.h>

/* Develop movies as F-Log: Fujifilm's log curve and the F-Gamut matrix over
 * neutral processing, in the movie live view and in the recording, exposed for
 * that curve where the body can. Photos and every saved setting stay as they
 * are. It goes before the headroom view. The film underneath is the caller's:
 * ask lib/films for PROVIA (FM_Films_requestMovie). Any task. */
void FM_Development_setMovieLog(bool on);
/* UI task: show a change in a live view that already runs. */
void FM_Development_refreshMovieLog(void);

#endif

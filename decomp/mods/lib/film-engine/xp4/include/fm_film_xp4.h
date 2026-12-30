#ifndef FM_FILM_XP4_H
#define FM_FILM_XP4_H

#include <stdbool.h>
#include <stdint.h>
#include "fm_event.h"
#include "../../include/fm_film_engine.h"

/* What only the X-Processor 4 film stage says, for the film picker's own drawing. */

/* Live view's film slot was computed. lut_row: the LUT film row that develops as plain PROVIA, or -1. */
struct FM_FilmXp4LiveBuilt { int lut_row; };
FM_EVENT(FM_FilmXp4LiveBuilt, FM_EVENT_TASK, "live image parameter build", 0, 0);
/* Stock applied a status snapshot to live view: about once a frame. */
FM_NOTICE_EVENT(FM_FilmXp4LiveSynced, FM_EVENT_TASK, "live image parameter sync", 0, 0);

/* The LUT film row of the last slot computation, or -1. */
extern volatile int film_lut_selected;

/* The added film live view develops while the camera's own film is `stored`: the movie film in the movie position.
 * False for the camera's own. */
bool FM_FilmXp4_liveFilm(unsigned int stored, FM_FilmId *film);

/* A value live view develops with changed while the stock setting under it stayed the same (an added film over PROVIA,
 * a half step over a whole one): have stock rebuild live view. The .refresh of XPP_MENU_STOCK_ROWS; `key` is the
 * picker's and is not read. */
void FM_FilmXp4_rebuildLive(unsigned int key);

#endif

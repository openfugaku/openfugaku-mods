#ifndef FM_FILM_XPP_H
#define FM_FILM_XPP_H

#include <stdbool.h>
#include <stdint.h>
#include "fm_event.h"
#include "../../include/fm_film_engine.h"
#include "target/fm_film_look.h"

/* What only the X-Processor Pro film stage says, for lib/film-tables, lib/luts and the film bracket. */

#define FM_FILM_XPP_STOCK (-1)

/* A still's film slot was chosen: the shot's record, its COLOR option, the film (FM_FILM_XPP_STOCK for the
 * camera's own), a prepared look's fingerprint and the token of its grade (fm_film_active_look.h, 0 for none). */
struct FM_FilmXppStillBuilding {
    const unsigned char *shot;
    unsigned int color;
    int film;
    unsigned int fingerprint;
    uint32_t grade;
};
FM_EVENT(FM_FilmXppStillBuilding, FM_EVENT_TASK, "still profile task", 0, 0);

/* What the still's table pass (lib/film-tables) has for a film at a COLOR option: a table of the film's own, or a
 * prepared look's. A grade then goes over that table, not into the camera's own stages. */
#define FM_FILM_XPP_CONVERSION_COLOR (-1)       /* the open RAW CONVERSION's COLOR */
struct FM_FilmXppTable { bool film, prepared; };
struct FM_FilmXppTableAsked { int film; int color; struct FM_FilmXppTable *table; };
FM_EVENT(FM_FilmXppTableAsked, FM_EVENT_TASK, "stock film profile build task", 0, 0);

/* A profile's color row is about to be read, in shooting and in playback. */
struct FM_FilmXppProfileBuilt { int film; unsigned int color_index; };
FM_EVENT(FM_FilmXppProfileBuilt, FM_EVENT_TASK, "stock film profile build task", 0, 0);

/* A film bracket frame's slot: frame `ordinal`'s own film, never the one live view has. */
unsigned int FM_FilmXpp_bracketSlot(unsigned int out, unsigned int stored, unsigned int ordinal);
/* Whether the running build of this core has a prepared look. */
bool FM_FilmXpp_isPrepared(void);

/* raw-conversion, or no-raw-conversion: the grade (fm_film_recipe.h) over the film of the next RAW conversions, 0 for
 * none. It is copied; set it between conversions. */
struct FM_FilmGrade;
void FM_FilmXpp_setConversionGrade(const struct FM_FilmGrade *grade);
/* The grade over the open conversion's film, or 0. */
const struct FM_FilmGrade *FM_FilmXpp_conversionGrade(void);

/* live-rebuild, or no-live-rebuild: rebuild live view under the same stock film. */
void FM_FilmXpp_rebuildLive(void);

#endif

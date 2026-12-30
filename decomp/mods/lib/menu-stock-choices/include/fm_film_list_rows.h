/* The rows of a body's FILM SIMULATION lists where added films are choices of the stock setting
 * (xpp/choice.c): one row per film, and one for a film with its filters. */
#ifndef FM_FILM_LIST_ROWS_H
#define FM_FILM_LIST_ROWS_H
#include "fm_event.h"
#include "fm_film_groups.h"

/* The body's rows in picker order (rows.c beside its film_body header). */
extern const struct film_row film_rows_of_body[];
extern const unsigned int film_rows_of_body_count;

/* Whether a list whose setting shows `current` leaves out `key`: its row's films are all hidden
 * (lib/films) and the setting does not show one of them. */
int FM_filmChoiceHidden(unsigned int key, unsigned int current);

/* The hidden rows changed. A list of films besides FILM SIMULATION's own installs
 * FM_filmChoiceHidden and lays its rows out again. */
FM_NOTICE_EVENT(FM_FilmRowsHidden, FM_EVENT_TASK, "the task that changed the list", FM_EVENT_MAY_SCHEDULE, 0);

#endif

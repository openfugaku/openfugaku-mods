#ifndef FM_FILM_LISTS_H
#define FM_FILM_LISTS_H

/* A feature over the camera's film lists includes this header: the body's
 * wiring links what fills lib/films with its films and what follows it into
 * the camera's own lists.
 *
 * FM_FILM_LISTS_REGISTERED: 1 where lib/films has the body's films and their
 * rows. 0 where the camera lists stock's films only, and its pickers ask
 * FM_StockFilmHiddenKeys (fm_stock_settings.h) which to leave out.
 * FM_FILM_LISTS_ROWS: the most rows FM_FILMS_ROWS can have, a plain number that a page of films reserves. */
#include <target/fm_film_lists_facts.h>

#endif

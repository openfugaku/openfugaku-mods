#ifndef FM_STOCK_MOVIE_FILM_H
#define FM_STOCK_MOVIE_FILM_H

#include <stdbool.h>

/* The camera's own film setting for movies, extended with the added films.
 * Provisional: only X-Processor 4 bodies have such a setting among those the
 * mods support, and only lib/menu-stock-choices/film-movie answers. */

/* Add the films to the setting's lists and restore a saved one. Once, from FM_BootSettings. */
void FM_StockMovieFilm_enroll(void);
/* Whether a chosen added film is in effect and shown. */
void FM_StockMovieFilm_offer(bool offered);
/* The id of the added film chosen while the setting holds `stored`, or -1 for the camera's own film. */
int FM_StockMovieFilm_added(unsigned int stored);

#endif

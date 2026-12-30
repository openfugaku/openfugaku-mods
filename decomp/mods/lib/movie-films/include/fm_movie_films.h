#ifndef FM_MOVIE_FILMS_H
#define FM_MOVIE_FILMS_H

/* FM_MOVIE_FILMS_CAMERA_LIST: 1 where the camera has its own film setting for
 * movies, whose lists the added films join (fm_stock_movie_film.h). 0 where
 * movies develop with the film for stills, and a list of all films is needed. */
#include "fm_film_lists.h"
#include <target/fm_movie_films_facts.h>

#if FM_MOVIE_FILMS_CAMERA_LIST
#include "fm_films.h"

/* Add the added films to the camera's lists. From FM_BootSettings, before the
 * camera restores a saved choice. */
void FM_MovieFilms_start(void);
/* While not offered, a chosen added film is not in effect. It stays chosen. */
void FM_MovieFilms_offer(bool offered);
/* The added film chosen where the camera's setting holds `stored`; false for the camera's own films. */
bool FM_MovieFilms_chosen(unsigned int stored, FM_FilmId *film);
#endif

#endif

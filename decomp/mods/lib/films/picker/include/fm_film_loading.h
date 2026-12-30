#ifndef FM_FILM_LOADING_H
#define FM_FILM_LOADING_H

/* The loader of SD card films (films/files) and the choices made from film_users.
 * publishing: the choices still take the last film_users, so it must not change yet.
 * releaseFilms: film_users is about to be filled again and says it holds none.
 * watching: a change of SD card must be noticed although nothing else looks.
 * sdCardChanged: the SD card the films came from may be another. */
int FM_FilmPicker_publishing(void);
void FM_FilmPicker_releaseFilms(void);
int FM_FilmPicker_watching(void);
void FM_FilmPicker_sdCardChanged(void);

#endif

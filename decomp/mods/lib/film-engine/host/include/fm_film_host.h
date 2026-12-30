#ifndef FM_FILM_HOST_H
#define FM_FILM_HOST_H

#include "../../include/fm_film_provider.h"
#include "../../include/fm_film_still.h"
#include "target/fm_film_look.h"

/* What a development came out as. */
typedef struct { FM_FilmAnswer answer; FM_FilmId film; unsigned int tag; unsigned short gain; } FM_FilmHostPicture;

/* Develop the picture `picture_id`. `during` runs between the start of the development and its stages, as another
 * task would. A still keeps a record of the picture. */
FM_FilmHostPicture FM_FilmHost_develop(unsigned long picture_id, const FM_FilmDevelopment *, void (*during)(void));
/* The picture whose metadata is written next. */
void FM_FilmHost_writeMetadata(unsigned long picture_id);
void FM_FilmHost_setMovieMode(bool movie);
/* The film movies were last published with. */
FM_FilmId FM_FilmHost_movieFilm(void);

#endif

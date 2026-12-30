#include "fm_event.h"
#include "film_xt20.h"
#include "../include/fm_film_xpp_private.h"

enum { MOVIE_DRIVE = 0x2c };
extern char movie_drive[];

bool FM_FilmXpp_inMovie(void)
{
    return (unsigned char)movie_drive[0] == MOVIE_DRIVE;
}

void FM_FilmEngine_refreshMovie(void)
{
    if (FM_FilmXpp_inMovie())
        (void)FM_FilmEngine_refresh(0);
}

#include "target/fm_still_compile.h"
#include "include/fm_still_film.h"

FM_EVENT_DEFINE(FM_StillFilmAsked);
FM_EVENT_DEFINE(FM_StillFilmNameAsked);

FM_StillFilm FM_StillFilmOf(const FM_StillShot *shot)
{
    FM_StillFilm film = {.film = FM_STILL_NO_FILM};
    FM_StillFilmAsked_emit(&(struct FM_StillFilmAsked){shot, &film});
    return film;
}

const char *FM_StillFilmName(uint32_t film)
{
    const char *name = NULL;
    if (film != FM_STILL_NO_FILM)
        FM_StillFilmNameAsked_emit(&(struct FM_StillFilmNameAsked){film, &name});
    return name;
}

#include <stddef.h>
#include "registry.h"
#include "target/fm_film_look.h"

#define PROVIA 0u

static FM_FilmMovieRequest *requests;
FM_NOTICE_EVENT_DEFINE(FM_FilmMovieRequestChanged);

FM_FilmsResult FM_Films_requestMovie(FM_FilmMovieRequest *request)
{
    const FM_FilmMovieRequest *other;
    for (other = requests; other; other = other->next)
        if (other == request || (request->select && other->select && other->priority == request->priority))
            return FM_FILMS_REFUSED;
    /* A build without any set of films still asks for movies. */
    if (!requests)
        (void)FM_FilmEngine_setMovieSource(FM_Films_movieFilm);
    request->next = requests;
    requests = request;
    return FM_FILMS_DONE;
}

const FM_FilmMovieRequest *FM_Films_movieBlocked(void)
{
    const FM_FilmMovieRequest *request;
    for (request = requests; request; request = request->next)
        if (request->blocked && request->blocked())
            return request;
    return NULL;
}

void FM_Films_movieRequestChanged(void) { FM_FilmMovieRequestChanged_emit(); }

bool FM_Films_movieFilm(unsigned int stored, FM_FilmId *film)
{
    const FM_FilmMovieRequest *request, *selected = NULL;
    FM_FilmId candidate;
    *film = stored;
    for (request = requests; request; request = request->next)
        if (request->select && (!selected || request->priority > selected->priority) &&
            request->select(stored, &candidate)) {
            *film = candidate;
            selected = request;
        }
    if (selected && !FM_Films_listed(*film))
        *film = PROVIA;
    return selected != NULL;
}

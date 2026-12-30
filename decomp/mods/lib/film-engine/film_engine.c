/* What every generation shares: the look source, the preview and the stage
 * contributions. Entry into the engine is the provider's. */
#include <stddef.h>
#include "include/fm_film_provider.h"
#include "include/fm_film_still.h"
#include "target/fm_film_look.h"

FM_EVENT_DEFINE(FM_FilmStillNext);
FM_EVENT_DEFINE(FM_FilmMovieModeChanged);
FM_EVENT_DEFINE(FM_FilmLiveDeveloping);
FM_EVENT_DEFINE(FM_FilmLiveGradeAsked);

static FM_FilmLookSource look_source;
static FM_FilmMovieSource movie_source;
static FM_FilmContribution *contributions;

static volatile bool concurrent;

static FM_FilmLook preview;
static volatile FM_FilmId preview_film;
static volatile bool previewing;

bool FM_FilmEngine_setLookSource(FM_FilmLookSource source)
{
    if (look_source || !source)
        return false;
    look_source = source;
    return true;
}

bool FM_FilmEngine_setMovieSource(FM_FilmMovieSource source)
{
    if (movie_source || !source)
        return false;
    movie_source = source;
    return true;
}

void FM_FilmEngine_developConcurrently(void)
{
    concurrent = true;
}

bool FM_FilmEngine_developsConcurrently(void)
{
    return concurrent;
}

bool FM_FilmEngine_hasMovieSource(void)
{
    return movie_source != NULL;
}

bool FM_FilmEngine_askMovie(unsigned int stored, FM_FilmId *film)
{
    *film = stored;
    return movie_source && movie_source(stored, film);
}

FM_FilmAnswer FM_FilmEngine_ask(const FM_FilmDevelopment *development, FM_FilmId *film, FM_FilmLook *look)
{
    FM_FilmAnswer answer;
    *film = development->stored;
    if (!look_source)
        return FM_FILM_STOCK;
    answer = look_source(development, film, look);
    if (answer != FM_FILM_STOCK && look && previewing && *film == preview_film) {
        *look = preview;
        return FM_FILM_ADDED;
    }
    return answer;
}

bool FM_FilmEngine_preview(FM_FilmId film, const FM_FilmLook *look)
{
    if (!look || !FM_FilmEngine_supports(FM_FILM_CAN_PREVIEW))
        return false;
    if (film != preview_film)
        previewing = false;
    preview = *look;
    preview_film = film;
    previewing = true;
    return true;
}

void FM_FilmEngine_endPreview(void)
{
    previewing = false;
}

void FM_FilmEngine_contribute(FM_FilmContribution *contribution)
{
    FM_FilmContribution **at = &contributions;
    while (*at && (*at)->order <= contribution->order) {
        if (*at == contribution)
            return;
        at = &(*at)->next;
    }
    contribution->next = *at;
    *at = contribution;
}

void FM_FilmEngine_edit(FM_FilmStage stage, const FM_FilmStageEdit *edit)
{
    const FM_FilmContribution *contribution;
    for (contribution = contributions; contribution; contribution = contribution->next)
        if (contribution->stage == stage)
            contribution->edit(edit);
}

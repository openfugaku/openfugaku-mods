#include <stddef.h>
#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "include/fm_film_host.h"

enum { RECORDS = 4, STOCK_GAIN = 512 };

static struct { unsigned long picture; FM_FilmStill still; } records[RECORDS];
static unsigned int next;
static unsigned long metadata;
static bool in_movie;
static FM_FilmId movie_film, conversion_film;
static bool converting;

static bool find(unsigned long picture, FM_FilmStill *still)
{
    unsigned int i;
    for (i = 0; i != RECORDS; ++i)
        if (picture && records[i].picture == picture) {
            *still = records[i].still;
            return true;
        }
    return false;
}

FM_FilmHostPicture FM_FilmHost_develop(unsigned long picture_id, const FM_FilmDevelopment *development,
                                       void (*during)(void))
{
    FM_FilmLook look = {0, STOCK_GAIN};
    FM_FilmLevels levels = {.color = 128};
    FM_FilmHostPicture picture;
    unsigned short gain;
    picture.answer = FM_FilmEngine_ask(development, &picture.film, &look);
    if (during)
        during();
    picture.tag = look.tag;
    gain = look.gain;
    FM_FilmStageEdit edit = {.film = picture.film, .added = picture.answer == FM_FILM_ADDED, .levels = &levels};
    FM_FilmEngine_edit(FM_FILM_STAGE_LEVELS, &edit);
    edit.gain = &gain;
    FM_FilmEngine_edit(FM_FILM_STAGE_GAIN, &edit);
    picture.gain = gain;
    if (development->purpose == FM_FILM_STILL) {
        records[next].picture = picture_id;
        records[next].still = (FM_FilmStill){
            .chosen = development->stored, .film = picture.film, .color_level = levels.color, .toned = levels.toned,
            .color_space = development->color_space,
        };
        next = (next + 1) % RECORDS;
    }
    return picture;
}

void FM_FilmHost_writeMetadata(unsigned long picture_id) { metadata = picture_id; }
FM_FilmId FM_FilmHost_movieFilm(void) { return movie_film; }

void FM_FilmEngine_refreshMovie(void)
{
    if (in_movie)
        (void)FM_FilmEngine_askMovie(0, &movie_film);
}

void FM_FilmHost_setMovieMode(bool movie)
{
    bool was_movie = in_movie;
    in_movie = movie;
    FM_FilmEngine_refreshMovie();
    FM_FilmMovieModeChanged_emit(&(struct FM_FilmMovieModeChanged){was_movie, movie});
}

FM_FilmDevelops FM_FilmEngine_develops(const FM_FilmLook *look) { (void)look; return FM_FILM_DEVELOPS_ALL; }
FM_FilmRefresh FM_FilmEngine_refresh(FM_FilmId film) { (void)film; return FM_FILM_REFRESH_DONE; }
bool FM_FilmEngine_developing(const void *build, FM_FilmId *film) { (void)build; (void)film; return false; }
FM_FilmRefresh FM_FilmEngine_refreshState(FM_FilmId film) { (void)film; return FM_FILM_REFRESH_DONE; }
bool FM_FilmEngine_supports(FM_FilmCapability capability) { (void)capability; return true; }

bool FM_FilmConversion_film(FM_FilmId *film)
{
    if (converting)
        *film = conversion_film;
    return converting;
}
bool FM_FilmConversion_set(FM_FilmId film) { conversion_film = film; converting = true; return true; }
void FM_FilmConversion_clear(void) { converting = false; }

bool FM_FilmStill_read(const FM_StillShot *shot, FM_FilmStill *still) { return find(shot->picture_id, still); }
bool FM_FilmStill_readForMetadata(FM_FilmStill *still) { return find(metadata, still); }

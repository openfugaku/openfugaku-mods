#include "fm_event.h"
#include "fm_still_passes.h"
#include "include/fm_film_xp4_private.h"
#include "../include/fm_film_still.h"
#include "target/fm_film_look.h"

FM_EVENT_DEFINE(FM_FilmXp4LiveBuilt);
FM_NOTICE_EVENT_DEFINE(FM_FilmXp4LiveSynced);

volatile int film_lut_selected = -1;

static struct { FM_FilmId film; FM_FilmLook look; } copies[FM_FILM_XP4_COPIES];
static unsigned int used, next;
static unsigned int copying;

static const FM_FilmLook *copy_look(const FM_FilmDevelopment *development, FM_FilmId *film)
{
    const FM_FilmLook *look = 0;
    unsigned int at;

    if (FM_FilmEngine_ask(development, film, 0) != FM_FILM_ADDED)
        return 0;
    /* The copies are few and short: a build on another core waits for this one. */
    while (__atomic_exchange_n(&copying, 1, __ATOMIC_ACQUIRE)) {}
    for (at = 0; at < used && copies[at].film != *film; ++at) {}
    if (at == used) {
        at = used < FM_FILM_XP4_COPIES ? used : next++ % FM_FILM_XP4_COPIES;
        copies[at].film = *film;
        if (used < FM_FILM_XP4_COPIES)
            ++used;
    }
    if (FM_FilmEngine_ask(development, film, &copies[at].look) == FM_FILM_ADDED)
        look = &copies[at].look;
    __atomic_store_n(&copying, 0, __ATOMIC_RELEASE);
    return look;
}

static FM_FilmDevelopment development_for(unsigned int stored, FM_FilmPurpose purpose)
{
    FM_FilmDevelopment development = {.purpose = purpose, .stored = stored};
    FM_FilmId movie;

    if (FM_FilmXp4_inMovie() && FM_FilmEngine_askMovie(stored, &movie)) {
        development.purpose = FM_FILM_MOVIE;
        development.stored = movie;
    }
    return development;
}

const FM_FilmLook *FM_FilmXp4_look(unsigned int stored, FM_FilmPurpose purpose, FM_FilmId *film)
{
    const FM_FilmDevelopment development = development_for(stored, purpose);
    return copy_look(&development, film);
}

const FM_FilmLook *FM_FilmXp4_profileLook(unsigned int stored, unsigned int caller, FM_FilmId *film)
{
    return FM_FilmXp4_look(stored, FM_FilmXp4_isConversion(caller) ? FM_FILM_RAW_CONVERSION : FM_FILM_LIVE_VIEW, film);
}

bool FM_FilmXp4_liveFilm(unsigned int stored, FM_FilmId *film)
{
    const FM_FilmDevelopment development = development_for(stored, FM_FILM_LIVE_VIEW);
    return FM_FilmEngine_ask(&development, film, 0) == FM_FILM_ADDED;
}

const FM_FilmLook *FM_FilmXp4_bracketLook(unsigned int stored, unsigned int ordinal, FM_FilmId *film)
{
    const FM_FilmDevelopment development = {.purpose = FM_FILM_STILL, .stored = stored, .bracket = ordinal};
    return copy_look(&development, film);
}

FM_FilmDevelops FM_FilmEngine_develops(const FM_FilmLook *look)
{
    (void)look;
    return FM_FILM_DEVELOPS_ALL;
}

/* Stock builds the profile again and says nothing when it has. */
FM_FilmRefresh FM_FilmEngine_refresh(FM_FilmId film)
{
    (void)film;
    FM_FilmXp4_rebuildLive(0);
    return FM_FILM_REFRESH_UNKNOWN;
}

bool FM_FilmEngine_developing(const void *build, FM_FilmId *film) { (void)build; (void)film; return false; }

FM_FilmRefresh FM_FilmEngine_refreshState(FM_FilmId film)
{
    (void)film;
    return FM_FILM_REFRESH_UNKNOWN;
}

bool FM_FilmStill_read(const FM_StillShot *shot, FM_FilmStill *still) { (void)shot; (void)still; return false; }
bool FM_FilmStill_readForMetadata(FM_FilmStill *still) { (void)still; return false; }

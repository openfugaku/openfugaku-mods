/* lib/films/xt4 rebuild request: the selected added film changed under an unchanged stock
 * film. The X-T3's mechanism (lib/film-engine/xp4/single-latch/refresh.c, its README.md): the X-T4's
 * live_params_sync passes its snapshot and notify flag to a film field updater whose code is
 * the X-T3's word for word, comparing the snapshot's film byte (+0x88) with the cached copy
 * live_params_film_cache (test_body_constants.py checks both).
 *
 * A request from lib/menu-stock-choices (FM_FilmXp4_rebuildLive) makes the next notifying
 * sync see a difference: the cached byte is set to a value the snapshot's byte cannot equal,
 * and the updater itself restores it and raises stock's rebuild request, as for a stock film
 * change. The processing hooks (processing.c) then read the new key in the rebuild. The
 * request is a flag, not a count. Nothing is stored in the stock film setting.
 *
 * A film that differs from the one the last forced rebuild was for forces one too: a film restored at start-up,
 * which is applied without a request, then shows in the live view without a visit to the menu. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/fm_film_xp4_private.h"

enum { SNAPSHOT_FILM = 0x88 };      /* the film byte of a status snapshot */

extern volatile unsigned char live_params_film_cache[];     /* the updater's cached film byte */

X70_SHARED static volatile unsigned int rebuild_requested, rebuilt_film;
/* Diagnostics, read by the tests. */
X70_SHARED volatile unsigned int film_xt4_rebuild_requests, film_xt4_rebuild_syncs;

void FM_FilmXp4_rebuildLive(unsigned int key)
{
    (void)key;
    ++film_xt4_rebuild_requests;
    rebuild_requested = 1;
}

/* The film the live view develops for the camera's `stored` one: its id plus one, 0 for the camera's own. */
static unsigned int live_film(unsigned int stored)
{
    static FM_FilmDevelopment development = {.purpose = FM_FILM_LIVE_VIEW}; /* only the sync asks */
    FM_FilmId film;
    development.stored = stored;
    return FM_FilmEngine_ask(&development, &film, 0) == FM_FILM_ADDED ? film + 1u : 0;
}

/* live_params_sync(snapshot, notify). */
int live_params_sync_hook(unsigned int *args)
{
    const unsigned char *snapshot = (const unsigned char *)args[0];
    const unsigned int film = args[1] ? live_film(snapshot[SNAPSHOT_FILM]) : 0;

    if (args[1] && (rebuild_requested || film != rebuilt_film)) {
        rebuild_requested = 0;
        rebuilt_film = film;
        *live_params_film_cache = (unsigned char)~snapshot[SNAPSHOT_FILM];
        ++film_xt4_rebuild_syncs;
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(live_params_sync, live_params_sync_hook);

/* The rebuild of live view for a value stock does not hold: it changed under an unchanged stock setting (an added
 * film over PROVIA, a half step of HIGHLIGHT or SHADOW TONE over the whole step next to it, tone-steps).
 *
 * Stock rebuilds the live view only from its sync of the live image parameters
 * (live_params_sync): the film field updater compares the status snapshot's film byte with a
 * cached copy and, when they differ and the sync notifies, raises stock's rebuild request. A
 * request (FM_FilmXp4_rebuildLive, the .refresh of XPP_MENU_STOCK_ROWS) makes the next notifying
 * sync see a difference: the cached byte is set to a value the snapshot's byte cannot equal, and
 * the updater itself restores it and raises stock's request, as for a stock film change. The
 * processing hooks (processing.c, and tone-steps' own) then read their values in the rebuild.
 *
 * The request is a flag, not a count: a notifying sync takes it, and a change made meanwhile
 * is seen by that rebuild, which reads the values when it runs. Nothing is stored in a stock
 * setting. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/fm_film_xp4_private.h"

enum { SNAPSHOT_MOVIE = 0x29, SNAPSHOT_FILM = 0x88 }; /* mode & film bytes of a status snapshot */

extern volatile unsigned char live_params_film_cache[];     /* the updater's cached film byte */
extern volatile unsigned char live_params_movie_cache[];    /* the updater's cached movie-mode byte */

X70_SHARED static volatile unsigned int rebuild_requested;
/* Diagnostics, read by the tests. */
X70_SHARED volatile unsigned int film_xt3_rebuild_requests, film_xt3_rebuild_syncs;

void FM_FilmXp4_rebuildLive(unsigned int key)
{
    (void)key;
    ++film_xt3_rebuild_requests;
    rebuild_requested = 1;
}

/* live_params_sync(snapshot, notify): force a film rebuild when an added film changed under
 * an unchanged stock PROVIA byte, or when the snapshot switches between still and movie mode
 * (both modes may hold stock PROVIA underneath different added films). */
int live_params_sync_hook(unsigned int *args)
{
    const unsigned char *snapshot = (const unsigned char *)args[0];

    if (args[1] && (rebuild_requested || snapshot[SNAPSHOT_MOVIE] != *live_params_movie_cache)) {
        rebuild_requested = 0;
        *live_params_film_cache = (unsigned char)~snapshot[SNAPSHOT_FILM];
        ++film_xt3_rebuild_syncs;
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(live_params_sync, live_params_sync_hook);

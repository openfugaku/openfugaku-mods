/* lib/films/picker/xpro3-200-xp4 rebuild request (#2094's lib/films/xe4): the selected added film changed under an unchanged stock film
 * (README.md). The port of lib/films/xt3's refresh.c.
 *
 * An added film is a film_choice_key over PROVIA, so stock's film field does not move when the key
 * does. Stock rebuilds the live view from its sync of the live image parameters (live_params_sync
 * 0x21d4974, snapshot r0, notify r1): the film field updater 0x21d35cc compares the snapshot's film
 * byte (+0x88) with its cached copy (live_params_film_cache 0x31a5624 = 0x31a559c + 0x88) and,
 * when they differ, stores the new byte and, with notify set, raises stock's rebuild request. A
 * request from lib/menu-stock-choices (FM_FilmXp4_rebuildLive) makes the next notifying sync see a
 * difference: the cached byte is set to a value the snapshot's byte cannot equal, and the updater
 * itself restores it and raises the request, as for a stock film change. The processing hooks
 * (processing.c) then read the new key in the rebuild. Nothing is stored in the stock film setting. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/fm_film_xp4_private.h"

#ifdef XP4_FILM_SNAPSHOT_FILM
enum { SNAPSHOT_FILM = XP4_FILM_SNAPSHOT_FILM };   /* X-Pro3 2.00: +0x78 (updater 0x2101828, live-params -0x10) */
#else
enum { SNAPSHOT_FILM = 0x88 };      /* the film byte of a status snapshot */
#endif

extern volatile unsigned char live_params_film_cache[];     /* the updater's cached film byte */

X70_SHARED static volatile unsigned int rebuild_requested;
/* The film the last forced rebuild was for: a film that changed without a request (the boot restore of
 * a saved film, which lib/menu-stock-choices applies with no refresh) forces one too, so the live view
 * shows the restored film without a menu visit. */
X70_SHARED static volatile int rebuilt_film = -1;
/* Diagnostics, read by the tests. */
X70_SHARED volatile unsigned int film_xe4_rebuild_requests, film_xe4_rebuild_syncs;
#ifdef XPP_DOZE_WAKE_HOLD
/* Calls of stock live_params_sync = live view frames applied (about one per frame once live view runs): the QUICK START
 * wake hold counts them as its "live view is back" signal (quick-start ui_doze.c). */
X70_SHARED volatile unsigned int film_xe4_live_syncs;
#endif

void FM_FilmXp4_rebuildLive(unsigned int key)
{
    (void)key;
    ++film_xe4_rebuild_requests;
    rebuild_requested = 1;
}

/* live_params_sync(snapshot, notify). */
int live_params_sync_hook(unsigned int *args)
{
    const unsigned char *snapshot = (const unsigned char *)args[0];

#ifdef XPP_DOZE_WAKE_HOLD
    ++film_xe4_live_syncs;
#endif
    FM_FilmXp4LiveSynced_emit();
    /* The film that stands on PROVIA, whatever stock's film is now. */
    FM_FilmId film;
    int chosen = FM_FilmEngine_ask(&(FM_FilmDevelopment){.purpose = FM_FILM_LIVE_VIEW}, &film, 0) == FM_FILM_STOCK
        ? -1 : (int)film;
    if (args[1] && (rebuild_requested || chosen != rebuilt_film)) {
        rebuild_requested = 0;
        rebuilt_film = chosen;
        *live_params_film_cache = (unsigned char)~snapshot[SNAPSHOT_FILM];
        ++film_xe4_rebuild_syncs;
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(live_params_sync, live_params_sync_hook);

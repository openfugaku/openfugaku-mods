/* Live color rebuild for films sharing one native film value. */
#include "fm_event.h"
#include "film_xt20.h"
#include "../include/fm_film_xpp_private.h"
#include "fm_hook.h"

extern const volatile unsigned char ui_mode[];
extern const volatile unsigned char live_parameters_suspended[];
extern const volatile unsigned char live_color_status[];
/* Native stored film in the live snapshot consumed by the profile builder. */
extern const volatile unsigned char live_color_film[];
extern volatile unsigned char live_color_dirty[];

enum { REC_MODE = 3, COLOR_READY = 0x80, COLOR_DIRTY = 0x10 };
static int last_film = FM_FILM_XPP_STOCK;
static volatile unsigned int refresh_requested;
volatile unsigned int film_xt20_live_rebuilds;

bool FM_FilmXpp_rebuildsLive(void) { return true; }
void FM_FilmXpp_rebuildLive(void)
{
    __atomic_store_n(&refresh_requested, 1, __ATOMIC_RELEASE);
}

/* The native live service reaches this stage even when its film cache is
 * unchanged. Schedule a rebuild there, with the same ready check and dirty
 * bit the native film updater uses. The stock body builds and publishes the
 * profile using the existing recipe hooks and clears the flag itself. */
int film_xt20_live_refresh(unsigned int *args)
{
    FM_FilmDevelopment development;
    FM_FilmId film;
    unsigned int requested;
    int shown;

    (void)args;
    if (*ui_mode != REC_MODE || *live_parameters_suspended || !(*live_color_status & COLOR_READY))
        return 0;
    development = FM_FilmXpp_liveDevelopment(*live_color_film);
    shown = FM_FilmEngine_ask(&development, &film, 0) == FM_FILM_STOCK ? FM_FILM_XPP_STOCK : (int)film;
    requested = __atomic_exchange_n(&refresh_requested, 0, __ATOMIC_ACQ_REL);
#ifdef XPP_LIVE_TRACK_POLICY
    /* A DRIVE preview can select a movie film and then cancel it without
     * changing the stored value. Both films can be stock, even PROVIA. */
    static unsigned int last_movie;
    unsigned int movie = development.purpose == FM_FILM_MOVIE ? development.stored + 1u : 0;
    if (movie != last_movie) {
        last_movie = movie;
        requested = 1;
    }
#endif
    if (shown == last_film && !requested)
        return 0;
    last_film = shown;
    /* Other native updates share this byte. Retry if an intervening store
     * invalidates the exclusive access, preserving its other work bits. */
    if (!(__atomic_fetch_or(live_color_dirty, COLOR_DIRTY, __ATOMIC_RELAXED) & COLOR_DIRTY))
        ++film_xt20_live_rebuilds;
    return 0;
}
FM_HOOK_ENTRY_ARGS(live_color_rebuild_if_dirty, film_xt20_live_refresh);

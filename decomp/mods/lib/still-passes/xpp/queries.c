#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "fm_still_queries.h"
#include "xpp_shuffle.h"
#include "../include/fm_still_film.h"

FM_EVENT_DEFINE(FM_XppFilmTableIsPreparedAsked);

int FM_XppFilmTableIsPreparedAsk(const FM_XppStillSource *source)
{
    int prepared = 0, answered = 0;
    const struct FM_XppFilmTableIsPreparedAsked asked = { source, &prepared, &answered };
    FM_XppFilmTableIsPreparedAsked_emit(&asked);
    return answered ? prepared : 0;
}

FM_EVENT_DEFINE(FM_StillReached);
FM_EVENT_DEFINE(FM_StillSmallReached);
FM_EVENT_DEFINE(FM_XppStillRunStarting);
FM_NOTICE_EVENT_DEFINE(FM_XppStillRunFinished);
FM_EVENT_DEFINE(FM_XppStillPlaneOpening);
FM_NOTICE_EVENT_DEFINE(FM_XppStillPlaneClosed);
FM_EVENT_DEFINE(FM_XppStillArenaShareAsked);
FM_EVENT_DEFINE(FM_StillSavedWindowAsked);
FM_EVENT_DEFINE(FM_StillConversionAspectAsked);
FM_EVENT_DEFINE(FM_XppNextLookDrawn);

bool FM_XppStillSavedWindow(uint32_t x, uint32_t y, uint32_t width, uint32_t height, FM_StillRect *saved)
{
    bool answered = false, native_size = false;
    FM_StillSavedWindowAsked_emit(&(struct FM_StillSavedWindowAsked){
        x, y, width, height, saved, &answered, &native_size});
    return answered;
}

struct FM_StillDrawnLook xpp_effects_shuffle;

static void offer_drawn_look(void)
{
    FM_StillDrawnUse(&xpp_effects_shuffle);
}
FM_ON(FM_BootSettings, offer_drawn_look);

#if defined(XPP_FILM_REALA_ACE_STORED) || defined(XPP_FILM_LEICA_X_STORED)
/* The film byte of settings bank 0 is the main film: the next picture's, and
 * that of one whose request runs now. The developments are not recorded. */
#ifndef XPP_SETTINGS_BANK_FILM
#define XPP_SETTINGS_BANK_FILM 0x122
#endif
extern const volatile unsigned char persistent_settings_banks[];   /* read only */

static void answer_film(const struct FM_StillFilmAsked *asked)
{
    switch (persistent_settings_banks[XPP_SETTINGS_BANK_FILM]) {
#ifdef XPP_FILM_REALA_ACE_STORED
    case XPP_FILM_REALA_ACE_STORED:
        asked->film->film = 18;         /* lib/films' ids */
        break;
#endif
#ifdef XPP_FILM_LEICA_X_STORED
    case XPP_FILM_LEICA_X_STORED:
        asked->film->film = 24;
        break;
#endif
    }
}
FM_ON(FM_StillFilmAsked, answer_film);
#endif

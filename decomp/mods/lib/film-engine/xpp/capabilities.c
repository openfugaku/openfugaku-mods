#include "fm_event.h"
#include "fm_still_passes.h"
#include "x70mod.h"
#include "film_xt20.h"
#include "include/fm_film_xpp_private.h"
#include "../include/fm_film_still.h"

FM_FilmDevelops FM_FilmEngine_develops(const FM_FilmLook *look)
{
    return look->prepared ? FM_FILM_DEVELOPS_PART : FM_FILM_DEVELOPS_ALL;
}

/* Stock builds the profile again and says nothing when it has. */
FM_FilmRefresh FM_FilmEngine_refresh(FM_FilmId film)
{
    (void)film;
    FM_FilmXpp_rebuildLive();
    return FM_FILM_REFRESH_UNKNOWN;
}

FM_FilmRefresh FM_FilmEngine_refreshState(FM_FilmId film)
{
    (void)film;
    return FM_FILM_REFRESH_UNKNOWN;
}

bool FM_FilmEngine_supports(FM_FilmCapability capability)
{
    switch (capability) {
    case FM_FILM_CAN_CONVERT_RAW:
        return FM_FilmXpp_convertsRaw();
    case FM_FILM_CAN_MOVIE:
    case FM_FILM_CAN_PREVIEW:
    case FM_FILM_PREVIEW_IN_STILLS:
        return FM_FilmXpp_rebuildsLive();
    case FM_FILM_CAN_STORE_WIDE_IDS:
        return true;
    case FM_FILM_CAN_BRACKET:
#ifdef XPP_FILM_CARD_SNAPSHOTS      /* the bodies whose bracket frames carry their ordinal */
        return true;
#endif
    default:
        return false;
    }
}

bool FM_FilmStill_read(const FM_StillShot *shot, FM_FilmStill *still)
{
    (void)shot;
    (void)still;
    return false;
}

bool FM_FilmStill_readForMetadata(FM_FilmStill *still)
{
    (void)still;
    return false;
}

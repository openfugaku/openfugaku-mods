/* The film of the open RAW CONVERSION. The converter's own film setting stays PROVIA under it (the picker,
 * lib/films/xt20-raw-conversion). Without that picker (X-S10) no session has a film: each conversion develops with
 * the camera's film, the RAW's own or the one chosen on the page. */
#include "fm_event.h"
#include "x70mod.h"
#include "../include/fm_film_xp4_private.h"

enum { PLAY = 4, NO_FILM = -1 };
extern const volatile unsigned char ui_mode;
extern char raw_still_slot_return[];

X70_SHARED static int session = NO_FILM;

bool FM_FilmXp4_isConversion(unsigned int caller)
{
    return ui_mode == PLAY && caller == (unsigned int)raw_still_slot_return;
}

bool FM_FilmConversion_film(FM_FilmId *film)
{
    int value = __atomic_load_n(&session, __ATOMIC_ACQUIRE);
    if (ui_mode != PLAY || value < 0)
        return false;
    *film = (FM_FilmId)value;
    return true;
}

bool FM_FilmConversion_set(FM_FilmId film)
{
    __atomic_store_n(&session, (int)film, __ATOMIC_RELEASE);
    return true;
}

void FM_FilmConversion_clear(void)
{
    __atomic_store_n(&session, NO_FILM, __ATOMIC_RELEASE);
}

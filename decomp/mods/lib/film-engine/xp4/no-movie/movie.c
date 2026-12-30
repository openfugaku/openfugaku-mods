#include "fm_event.h"
#include "../include/fm_film_xp4_private.h"

bool FM_FilmXp4_inMovie(void) { return false; }
void FM_FilmEngine_refreshMovie(void) {}

bool FM_FilmEngine_supports(FM_FilmCapability capability)
{
    return capability == FM_FILM_CAN_STORE_WIDE_IDS || capability == FM_FILM_CAN_PREVIEW ||
           capability == FM_FILM_PREVIEW_IN_STILLS;
}

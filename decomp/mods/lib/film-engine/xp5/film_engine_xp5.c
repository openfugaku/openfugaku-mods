#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "../include/fm_film_provider.h"
#include "../include/fm_film_still.h"

void FM_FilmEngine_refreshMovie(void) {}
FM_FilmDevelops FM_FilmEngine_develops(const FM_FilmLook *look) { (void)look; return FM_FILM_DEVELOPS_NONE; }
FM_FilmRefresh FM_FilmEngine_refresh(FM_FilmId film) { (void)film; return FM_FILM_REFRESH_UNKNOWN; }
bool FM_FilmEngine_developing(const void *build, FM_FilmId *film) { (void)build; (void)film; return false; }
FM_FilmRefresh FM_FilmEngine_refreshState(FM_FilmId film) { (void)film; return FM_FILM_REFRESH_UNKNOWN; }
bool FM_FilmEngine_supports(FM_FilmCapability capability) { (void)capability; return false; }

bool FM_FilmConversion_film(FM_FilmId *film) { (void)film; return false; }
bool FM_FilmConversion_set(FM_FilmId film) { (void)film; return false; }
void FM_FilmConversion_clear(void) {}

bool FM_FilmStill_read(const FM_StillShot *shot, FM_FilmStill *still) { (void)shot; (void)still; return false; }
bool FM_FilmStill_readForMetadata(FM_FilmStill *still) { (void)still; return false; }

/* No added film in RAW CONVERSION on this body. */
#include "fm_event.h"
#include "../include/fm_film_xp4_private.h"

bool FM_FilmXp4_isConversion(unsigned int caller) { (void)caller; return false; }
bool FM_FilmConversion_film(FM_FilmId *film) { (void)film; return false; }
bool FM_FilmConversion_set(FM_FilmId film) { (void)film; return false; }
void FM_FilmConversion_clear(void) {}

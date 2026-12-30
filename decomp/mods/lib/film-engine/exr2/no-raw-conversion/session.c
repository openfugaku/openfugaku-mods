#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "../include/fm_film_exr2.h"

bool FM_FilmExr2_convertsRaw(void) { return false; }
bool FM_FilmConversion_film(FM_FilmId *film) { (void)film; return false; }
bool FM_FilmConversion_set(FM_FilmId film) { (void)film; return false; }
void FM_FilmConversion_clear(void) {}

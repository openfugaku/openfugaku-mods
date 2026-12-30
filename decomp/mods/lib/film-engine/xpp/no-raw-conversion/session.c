#include "fm_event.h"
#include "film_xt20.h"
#include "../include/fm_film_xpp_private.h"

bool FM_FilmXpp_convertsRaw(void) { return false; }
bool FM_FilmXpp_isConversion(unsigned int caller) { (void)caller; return false; }
bool FM_FilmConversion_film(FM_FilmId *film) { (void)film; return false; }
bool FM_FilmConversion_set(FM_FilmId film) { (void)film; return false; }
void FM_FilmConversion_clear(void) {}
const struct FM_FilmGrade *FM_FilmXpp_conversionGrade(void) { return 0; }
void FM_FilmXpp_setConversionGrade(const struct FM_FilmGrade *grade) { (void)grade; }

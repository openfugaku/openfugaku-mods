#include "include/fm_film_exr2.h"

FM_FilmDevelops FM_FilmEngine_develops(const FM_FilmLook *look)
{
    return look->ported || look->working_codes ? FM_FILM_DEVELOPS_PART : FM_FILM_DEVELOPS_ALL;
}

bool FM_FilmEngine_supports(FM_FilmCapability capability)
{
    /* A still taken during a preview develops with it. */
    if (capability == FM_FILM_CAN_CONVERT_RAW) return FM_FilmExr2_convertsRaw();
    return capability != FM_FILM_CAN_MOVIE || FM_FilmExr2_hasMovie();
}

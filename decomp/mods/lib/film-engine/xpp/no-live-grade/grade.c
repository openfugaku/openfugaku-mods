#include "fm_event.h"
#include "film_xt20.h"
#include "../include/fm_film_xpp_private.h"

bool FM_FilmXpp_isLiveProfile(const unsigned char *profile)
{
    (void)profile;
    return false;
}

const struct FM_FilmGrade *FM_FilmXpp_liveGrade(const unsigned char *profile)
{
    (void)profile;
    return 0;
}

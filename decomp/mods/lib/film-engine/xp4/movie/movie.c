/* live_params_movie_cache is the movie-mode byte of the live-params snapshot cache (+0x29): live_params_sync's movie
 * updater stores snapshot[0x29] there; 1 in movie mode (live view, movie film preview, movie recording), 0 in still
 * mode (X-T3 5.11 0x02e14605, X-S10 3.11 0x03316d05; targets/<target>.json). */
#include "fm_event.h"
#include "../include/fm_film_xp4_private.h"

extern volatile unsigned char live_params_movie_cache[];

bool FM_FilmXp4_inMovie(void)
{
    return *live_params_movie_cache == 1;
}

void FM_FilmEngine_refreshMovie(void)
{
    (void)FM_FilmEngine_refresh(0);
}

bool FM_FilmEngine_supports(FM_FilmCapability capability)
{
    return capability == FM_FILM_CAN_MOVIE || capability == FM_FILM_CAN_STORE_WIDE_IDS ||
           capability == FM_FILM_CAN_PREVIEW || capability == FM_FILM_PREVIEW_IN_STILLS;
}

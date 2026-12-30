/* The stored PROVIA byte stays zero when DRIVE previews a movie film
 * and when the preview is canceled. The old color bank must not survive. */
#include <assert.h>
#include "fm_film_xpp_private.h"

const volatile unsigned char ui_mode[] = {3}, live_parameters_suspended[] = {0};
const volatile unsigned char live_color_status[] = {0x80}, live_color_film[] = {0};
volatile unsigned char live_color_dirty[] = {2};
static int movie, recipe;
static unsigned int movie_film;

int film_xt20_live_refresh(unsigned int *args);
extern volatile unsigned int film_xt20_live_rebuilds;

FM_FilmDevelopment FM_FilmXpp_liveDevelopment(unsigned int stored)
{
    assert(stored == 0);
    return (FM_FilmDevelopment){
        .purpose = movie ? FM_FILM_MOVIE : FM_FILM_LIVE_VIEW,
        .stored = movie ? movie_film : stored,
    };
}

FM_FilmAnswer FM_FilmEngine_ask(const FM_FilmDevelopment *development, FM_FilmId *film, FM_FilmLook *look)
{
    assert(!look);
    if (development->purpose == FM_FILM_MOVIE || !recipe) return FM_FILM_STOCK;
    *film = 0x20;
    return FM_FILM_ADDED;
}

static void check_rebuild(unsigned int count)
{
    assert(film_xt20_live_refresh(0) == 0);
    assert(live_color_dirty[0] == (2 | 0x10));
    assert(film_xt20_live_rebuilds == count);
    live_color_dirty[0] = 2;  /* Stock consumed the request. */
    assert(film_xt20_live_refresh(0) == 0);
    assert(live_color_dirty[0] == 2 && film_xt20_live_rebuilds == count);
}

int main(void)
{
    assert(film_xt20_live_refresh(0) == 0 && live_color_dirty[0] == 2);
    movie = 1;
    check_rebuild(1);  /* PROVIA to forced PROVIA */
    movie_film = 1;
    check_rebuild(2);
    movie = 0;
    check_rebuild(3);
    recipe = 1;
    check_rebuild(4);
    movie = 1;
    movie_film = 0;
    check_rebuild(5);
    movie = 0;
    check_rebuild(6);
    FM_FilmXpp_rebuildLive();
    FM_FilmXpp_rebuildLive();
    check_rebuild(7);
    return 0;
}

#include "fm_movie_films.h"

#if FM_MOVIE_FILMS_CAMERA_LIST
#include "fm_stock_movie_film.h"

void FM_MovieFilms_start(void) { FM_StockMovieFilm_enroll(); }
void FM_MovieFilms_offer(bool offered) { FM_StockMovieFilm_offer(offered); }
bool FM_MovieFilms_chosen(unsigned int stored, FM_FilmId *film)
{
    int added = FM_StockMovieFilm_added(stored);
    if (added < 0) return false;
    *film = (FM_FilmId)added;
    return true;
}
#endif

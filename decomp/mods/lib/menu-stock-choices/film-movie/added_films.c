/* The film setting for movies on the X-Processor 4 bodies whose menu stores MOVIE SETTING >
 * FILM SIMULATION (UI_SETP_FILM_SIM_MOVIE, FILM_MOVIE_PROPERTY from
 * lib/menu-stock-choices/film-movie's include/<target>/film_movie_body.h) apart from stills
 * FILM SIMULATION, with movie, Fn and Q pickers of its own: the X-T3 5.11 (0x2ff, at bank0 +
 * 0x2af) and the X-S10 3.11 (0x449). Stock bypasses film tables when F-Log or HLG is active.
 * The body's added films are extra keys over PROVIA (key 0). The choice is kept in
 * FUJIMOD/SETTINGS.JSN under stock_choices ("film_simulation_movie"). The added films, their
 * keys and labels come from the body's film choice provider (fm_film_body.h). */
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "film_sims.h"
#include "fm_film_xpp_choices.h"
#include "film_movie_body.h"
#include "fm_stock_movie_film.h"

enum {
    MOVIE_FILM = FILM_MOVIE_PROPERTY,
    PROVIA = 0u,
    FIRST = FILM_BODY_FIRST,
};

/* Last applied added movie film key (FILM_BODY_FIRST up), or 0 for a stock movie film. */
X70_SHARED volatile unsigned int movie_film_choice_key;
/* Enrollment result (0 enrolled), -2 before boot settings. */
X70_SHARED volatile int movie_film_choice_status = -2;
X70_SHARED static volatile int withheld;

static int added(unsigned int key)
{
    return key >= FIRST && key < FIRST + FILM_BODY_COUNT;
}

static unsigned int current(void *unused)
{
    unsigned int key = movie_film_choice_key;
    (void)unused;
    if (withheld || !film_builtin_enabled) return X70_MOD_VALUE_NONE;
    if (x70_settings_current_stock(MOVIE_FILM) != PROVIA) return X70_MOD_VALUE_NONE;
    return added(key) ? key : X70_MOD_VALUE_NONE;
}

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    if (!added(key)) return;
    movie_film_choice_key = key;
    x70_settings_apply_stock(MOVIE_FILM, PROVIA);
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
    (void)key;
    movie_film_choice_key = 0;
}

XPP_MENU_STOCK_ROWS(movie_film_rows, film_simulation_movie, FIRST, film_choice_likes, film_labels,
    .refresh = FILM_BODY_REFRESH);

X70_STOCK_CHOICE(movie_film_choice, MOVIE_FILM, FIRST, "film_simulation_movie", film_choice_names,
    .current = current, .apply = apply, .clear = clear);

void FM_StockMovieFilm_enroll(void)
{
    if (movie_film_choice_status != -2) return;
    movie_film_choice_status = movie_film_choice_register();
    (void)xpp_menu_stock_show(MOVIE_FILM, FILM_BODY_COUNT);
}

void FM_StockMovieFilm_offer(bool offered) { withheld = !offered; }

int FM_StockMovieFilm_added(unsigned int stored)
{
    unsigned int key = movie_film_choice_key;
    if (stored != PROVIA || withheld || !film_builtin_enabled || !added(key)) return -1;
    return FM_filmIdForKey(key);
}

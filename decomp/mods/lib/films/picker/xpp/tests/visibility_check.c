/* The FILM SIMULATION filter of a body's rows over lib/films' hidden set. */
#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "fm_film_host.h"
#include "fm_film_list_rows.h"
#include "fm_film_xpp_choices.h"
#include "fm_films.h"

/* The body's rows as a set of films, as choice.c describes them, and one SD card film. */
enum { SD_CARD_FILM = 205 };
static unsigned int film_count(void)
{
    unsigned int i, n = FILM_BODY_CARDS ? 1 : 0;
    for (i = 0; i < film_rows_of_body_count; ++i) n += film_rows_of_body[i].id_count;
    return n;
}
static bool describe(unsigned int index, FM_Film *film)
{
    unsigned int i;
    memset(film, 0, sizeof *film);
    film->place = index;
    for (i = 0; i < film_rows_of_body_count; index -= film_rows_of_body[i++].id_count)
        if (index < film_rows_of_body[i].id_count) {
            film->id = film_rows_of_body[i].ids[index];
            film->group = film_rows_of_body[i].id_count > 1 ? i + 1 : 0;
            return true;
        }
    film->id = SD_CARD_FILM;
    return true;
}
static FM_FilmSet set = {.count = film_count, .describe = describe};

volatile unsigned int film_card_count = 1;
unsigned char film_card_ids[FILM_BODY_CARDS] = {SD_CARD_FILM};
int FM_filmCardIdForKey(unsigned int key)
{
    return FILM_BODY_CARDS && key == FILM_CHOICE_CARD_FIRST ? SD_CARD_FILM : -1;
}

static void still_next(const struct FM_FilmStillNext *next) { (void)next; }
FM_ON(FM_FilmStillNext, still_next);
static void live_developing(const struct FM_FilmLiveDeveloping *live) { (void)live; }
FM_ON(FM_FilmLiveDeveloping, live_developing);
static void live_grade(const struct FM_FilmLiveGradeAsked *asked) { (void)asked; }
FM_ON(FM_FilmLiveGradeAsked, live_grade);
static void mode_changed(const struct FM_FilmMovieModeChanged *change) { (void)change; }
FM_ON(FM_FilmMovieModeChanged, mode_changed);
static void movie_request_changed(void) {}
FM_ON(FM_FilmMovieRequestChanged, movie_request_changed);

static unsigned int layouts, notices;
static void rows_hidden(void) { ++notices; }
FM_ON(FM_FilmRowsHidden, rows_hidden);
static xpp_menu_stock_hidden_fn *filter;
static enum { POST_NOW, POST_LATER, POST_REFUSE } post_mode;
static void (*pending)(void);
static int hide_during_layout;

int x70_menu_post(void (*callback)(void))
{
    assert(!pending);
    if (post_mode == POST_REFUSE) return -1;
    if (post_mode == POST_LATER) pending = callback;
    else callback();
    return 0;
}
static void run_pending(void)
{
    void (*callback)(void) = pending;
    assert(callback);
    pending = 0;
    callback();
}
int xpp_menu_stock_filter(unsigned int setting, xpp_menu_stock_hidden_fn *hidden)
{
    assert(setting == FILM_BODY_PROPERTY);
    filter = hidden;
    return 0;
}
int xpp_menu_stock_relayout(unsigned int setting)
{
    assert(setting == FILM_BODY_PROPERTY);
    ++layouts;
    if (hide_during_layout) {
        hide_during_layout = 0;
        assert(FM_Films_hide(3, true) == FM_FILMS_DONE);
    }
    return 0;
}

int main(void)
{
    const int acros = FM_FilmGroups_findId(film_rows_of_body, film_rows_of_body_count, 22);
    const struct film_row *row = &film_rows_of_body[acros];
    unsigned int films[FM_FILMS_ID_LIMIT / 32] = {0};
    unsigned int parent, child, before;
    assert(acros >= 0 && row->id_count == 4 && row->key_count == 5);
    parent = row->keys[0];
    child = row->keys[3];

    /* Films arriving hide nothing and touch no list. */
    assert(FM_Films_provide(&set) == FM_FILMS_DONE);
    FM_Event_dispatchState(__start_fm_ev_FM_BootBackground, __stop_fm_ev_FM_BootBackground);
    assert(!filter && !layouts && !notices);
    assert(!FM_filmChoiceHidden(parent, 0) && FM_Films_count(FM_FILMS_INSTALLED) == film_count());

    /* A row leaves with all of its keys, once, and stays while the setting shows one of them. */
    assert(FM_Films_hide(22, true) == FM_FILMS_DONE && layouts == 1 && notices == 1);
    assert(filter(parent, 0) && filter(child, 0) && !filter(0, parent));
    assert(!filter(parent, child) && !filter(child, parent));

    /* A partly hidden row, saved by a camera that hides each filter on its own, stays. */
    films[0] = 1u << 20 | 1u << 21;
    FM_Films_setHidden(films);
    assert(layouts == 2 && !filter(parent, 0) && !filter(child, 0));
    /* A change that hides no other row lays nothing out. */
    films[0] = 1u << 20;
    before = layouts;
    FM_Films_setHidden(films);
    assert(layouts == before && notices == 2);

#if FILM_BODY_CARDS
    assert(FM_Films_hide(SD_CARD_FILM, true) == FM_FILMS_DONE);
    assert(filter(FILM_CHOICE_CARD_FIRST, 0) && !filter(FILM_CHOICE_CARD_FIRST, FILM_CHOICE_CARD_FIRST));
    assert(!filter(FILM_CHOICE_CARD_FIRST + 1, 0));
#endif

    /* While the UI queue is full the filter already stands; the next change asks again. */
    before = layouts;
    post_mode = POST_REFUSE;
    assert(FM_Films_hide(1, true) == FM_FILMS_DONE && filter(1, 0) && layouts == before);
    post_mode = POST_LATER;
    assert(FM_Films_hide(5, true) == FM_FILMS_DONE && pending);
    assert(FM_Films_hide(1, false) == FM_FILMS_DONE && layouts == before);
    /* A change during the layout needs another turn. */
    hide_during_layout = 1;
    run_pending();
    assert(layouts == before + 1 && pending);
    run_pending();
    assert(layouts == before + 2 && !pending && filter(3, 0));
    return 0;
}

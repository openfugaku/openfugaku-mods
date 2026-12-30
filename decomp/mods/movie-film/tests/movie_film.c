/* The film for movies over the real registry and the synthetic film engine. */
#undef NDEBUG
#include <assert.h>
#include "../movie_film.c"
#include "fm_film_host.h"

enum { VELVIA = 3, ACROS = 20, SD_CARD_FILM = 200 };

const struct x70_menu_item movie_film_item;
static void (*posted)(void);
static unsigned int refreshes;
int x70_menu_post(void (*callback)(void)) { posted = callback; return 0; }
void x70_menu_refresh(void) { ++refreshes; }
int x70_menu_refresh_choices(const struct x70_menu_item *item) { return item == &movie_film_item; }
int x70_menu_redraw_after_choice_close(const struct x70_menu_item *item) { return item == &movie_film_item; }
int x70_settings_start(struct x70_settings_file *file, int period) { (void)period; return file != &movie_film_settings; }
int x70_settings_register(struct x70_settings_file *file, int early) { (void)early; return file != &movie_film_settings; }

static const FM_Film films[] = {
    {.id = PROVIA, .place = 0, .caption = 0x1234, .artwork = 7, .identity = "Provia", .label = "Provia"},
    {.id = VELVIA, .place = 1, .identity = "Velvia", .label = "Velvia"},
    {.id = ACROS, .place = 2, .stills_only = true, .identity = "Acros", .label = "Acros"},
    {.id = SD_CARD_FILM, .place = 3, .identity = "200WARM.JSN", .label = "Warm"},
};
static unsigned int film_count = 4;
static unsigned int set_count(void) { return film_count; }
static bool set_describe(unsigned int index, FM_Film *film) { *film = films[index]; return true; }
static FM_FilmSet set = {.count = set_count, .describe = set_describe};

static void film_still_next(const struct FM_FilmStillNext *next) { (void)next; }
FM_ON(FM_FilmStillNext, film_still_next);
static void live_developing(const struct FM_FilmLiveDeveloping *live) { (void)live; }
FM_ON(FM_FilmLiveDeveloping, live_developing);
static void live_grade(const struct FM_FilmLiveGradeAsked *asked) { (void)asked; }
FM_ON(FM_FilmLiveGradeAsked, live_grade);
static void mode_changed(const struct FM_FilmMovieModeChanged *change) { (void)change; }
FM_ON(FM_FilmMovieModeChanged, mode_changed);

/* The film movies use while stills use Velvia: -1 for the film for stills. */
static int movie_film(void)
{
    FM_FilmId film;
    return FM_Films_movieFilm(VELVIA, &film) ? (int)film : -1;
}
static void load(const char *text) { assert(decode(text, (int)strlen(text)) == 1); }
static bool log_curve;
static bool log_blocks(void) { return log_curve; }

int main(void)
{
    static FM_FilmMovieRequest log = {.priority = 20, .blocked = log_blocks, .blocked_text = "FORCED F-LOG"};
    struct FM_ActionOption choice = {0};
    struct FM_Text text = {0};

    assert(FM_Films_provide(&set) == FM_FILMS_DONE);
    FM_Event_dispatchState(__start_fm_ev_FM_BootBackground, __stop_fm_ev_FM_BootBackground);
    assert(!posted);
    start();
    assert(movie_film() == -1 && read(0) == 0);

    /* SAME AS STILLS, then the films movies can use, with the camera's artwork and texts. */
    assert(count(0) == 4);
    option(0, 0, &choice);
    assert(!strcmp(choice.caption.utf8, "SAME AS STILLS"));
    option(0, 1, &choice);
    assert(!strcmp(choice.caption.utf8, "Provia") && choice.artwork.kind == FM_IconKind_ARTWORK && choice.artwork.value == 7);
    option(0, 3, &choice);
    assert(!strcmp(choice.caption.utf8, "Warm"));
    MovieFilm_rowText(&text);
    assert(!strcmp(text.utf8, "SAME AS STILLS") && !text.resource);

    /* A choice is saved by identity and published on the UI task. */
    assert(write(0, 1) == FM_Result_DONE && movie_film() == PROVIA && posted == refresh);
    posted();
    assert(refreshes == 1);
    MovieFilm_rowText(&text);
    assert(text.resource == 0x1234);
    assert(write(0, 3) == FM_Result_DONE && movie_film() == SD_CARD_FILM && read(0) == 3);
    assert(!strcmp(movie_film_preferences.film_simulation, "200WARM.JSN"));
    assert(write(0, 4) == FM_Result_REJECTED);

    /* A preview shows its film and leaves the choice alone. */
    assert(preview(0, 2) == FM_Result_DONE && movie_film() == VELVIA && read(0) == 3);
    assert(preview(0, 0) == FM_Result_DONE && movie_film() == -1);
    preview_end(0);
    assert(movie_film() == SD_CARD_FILM);

    /* The SD card is out: PROVIA develops, and the row keeps the saved name. */
    film_count = 3;
    posted = NULL;
    FM_Films_publish();
    assert(posted == refresh && movie_film() == PROVIA && read(0) == -1);
    memset(&text, 0, sizeof text);
    MovieFilm_rowText(&text);
    assert(!strcmp(text.utf8, "200WARM.JSN") && !text.resource);
    film_count = 4;
    FM_Films_publish();
    assert(movie_film() == SD_CARD_FILM);

    /* A film movies cannot develop, saved by another camera, and a hidden film are PROVIA. */
    load("{\"film_simulation\":\"Acros\"}");
    assert(movie_film() == PROVIA && read(0) == -1);
    load("{\"film_simulation\":\"Velvia\"}");
    assert(movie_film() == VELVIA);
    assert(FM_Films_hide(VELVIA, true) == FM_FILMS_DONE && movie_film() == PROVIA);
    assert(FM_Films_hide(VELVIA, false) == FM_FILMS_DONE);

    /* Under the log curve the row cannot be changed and the choice stays. */
    assert(FM_Films_requestMovie(&log) == FM_FILMS_DONE);
    log_curve = true;
    assert(!enabled(0) && write(0, 1) == FM_Result_REJECTED && read(0) == 2);
    MovieFilm_rowText(&text);
    assert(!strcmp(text.utf8, "FORCED F-LOG") && !text.resource);
    log_curve = false;
    assert(enabled(0));

    /* Hidden in HIDE FEATURES, movies use the film for stills. */
    feature_hidden = 1;
    assert(movie_film() == -1);
    feature_hidden = 0;

    assert(decode("{\"film_simulation\":4}", 21) == -22 && read(0) == 2);
    return 0;
}

/* FILM SIMULATION for movies, chosen apart from the film for stills (README.md).
 * Where the camera has such a setting itself, its lists show the added films. */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_film_engine.h"
#include "fm_films.h"
#include "fm_movie_films.h"

FM_FEATURE("MOVIE FILM SIMULATION");

#define MOVIE_PRIORITY 10
#define PROVIA 0u

#if FM_MOVIE_FILMS_CAMERA_LIST

static bool select_film(unsigned int stored, FM_FilmId *film)
{
    /* Always claim movie mode, so that a movie never develops with the added film chosen for stills:
     * PROVIA has no look of its own, and the camera develops the film its own setting has. */
    if (!FM_MovieFilms_chosen(stored, film))
        *film = PROVIA;
    return true;
}
static FM_FilmMovieRequest request = {.priority = MOVIE_PRIORITY, .select = select_film};

static void start(void)
{
    FM_MovieFilms_offer(!FM_FEATURE_HIDDEN());
    FM_MovieFilms_start();
    (void)FM_Films_requestMovie(&request);
}
FM_ON(FM_BootSettings, start);

static void features_changed(void)
{
    FM_MovieFilms_offer(!FM_FEATURE_HIDDEN());
    FM_FilmEngine_refreshMovie();
}
FM_ON(FM_FeaturesChanged, features_changed);

#else

#include <string.h>
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "../lib/settings/generated/movie.generated.h"

#define SAME_AS_STILLS "same_as_stills"

/* The lib/menu record the build writes for the declared row; after a commit it redraws the parent row. */
extern const struct x70_menu_item movie_film_item;
FM_NATIVE_SETTINGS_SHARED settings_movie_t movie_film_preferences = {SAME_AS_STILLS};
FM_NATIVE_SETTINGS_SHARED static volatile int ready;
/* The film shown while the picker is open: an id, STILLS for the film for stills, or NONE. */
enum { STILLS = -1, NONE = -2 };
FM_NATIVE_SETTINGS_SHARED static volatile int previewed = NONE;

static void copy_text(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0) == 0x80) --length;
    memcpy(out->utf8, text, length);
    out->utf8[length] = 0;
}

/* A film's place in the list, or -1. */
static int place_of(int film)
{
    FM_FilmId listed;
    unsigned int place;
    for (place = 0; film >= 0 && FM_Films_at(FM_FILMS_FOR_MOVIES, place, &listed); ++place)
        if (listed == (FM_FilmId)film) return (int)place;
    return -1;
}

static bool same_as_stills(void) { return !strcmp(movie_film_preferences.film_simulation, SAME_AS_STILLS); }

/* The film movies use, or STILLS. A saved film that is not offered develops as PROVIA. */
static int selected(void)
{
    int film = previewed;
    if (film != NONE) return film;
    if (same_as_stills()) return STILLS;
    film = FM_Films_lookup(movie_film_preferences.film_simulation);
    return place_of(film) < 0 ? (int)PROVIA : film;
}

static bool select_film(unsigned int stored, FM_FilmId *film)
{
    int chosen = selected();
    (void)stored;
    if (chosen < 0 || FM_FEATURE_HIDDEN()) return false;
    *film = (FM_FilmId)chosen;
    return true;
}
FM_NATIVE_SETTINGS_SHARED static FM_FilmMovieRequest request = {.priority = MOVIE_PRIORITY, .select = select_film};

static void refresh(void)
{
    FM_FilmEngine_refreshMovie();
    (void)x70_menu_refresh_choices(&movie_film_item);
    x70_menu_refresh();
}
static void changed(void)
{
    if (ready) (void)x70_menu_post(refresh);
}
static void preview_changed(void)
{
    if (ready) (void)x70_menu_post(FM_FilmEngine_refreshMovie);
}

/* ---- Saved choice. ---- */

static int decode(const char *text, int length)
{
    settings_movie_t candidate;
    if (json_parse_settings_movie_with_len(text, (size_t)length, &candidate)) return -22;
    movie_film_preferences = candidate;
    return 1;
}
static int encode(struct x70_json_writer *writer)
{
    return json_emit_settings_movie(&movie_film_preferences, 0, writer);
}
static void applied(int used) { (void)used; changed(); }
static char buffer[192];
FM_NATIVE_SETTINGS_SECTION(movie_film_settings, WHEN_READY, "movie", decode, encode, buffer, sizeof buffer, applied);

/* ---- Menu: SAME AS STILLS, then the films movies can use. An option's value is its place. ---- */

/* ---- Menu. ---- */
static int count(uint32_t item)
{
    (void)item;
    return 1 + (int)FM_Films_count(FM_FILMS_FOR_MOVIES);
}
static bool film_of(int value, int *film)
{
    FM_FilmId listed;
    if (!value) {
        *film = STILLS;
        return true;
    }
    if (value < 0 || !FM_Films_at(FM_FILMS_FOR_MOVIES, (unsigned int)value - 1, &listed)) return false;
    *film = (int)listed;
    return true;
}
/* The saved film's option, or -1 while the list does not have it. */
static int read(uint32_t item)
{
    int place;
    (void)item;
    if (same_as_stills()) return 0;
    place = place_of(FM_Films_lookup(movie_film_preferences.film_simulation));
    return place < 0 ? -1 : place + 1;
}
static void option(uint32_t item, int index, struct FM_ActionOption *out)
{
    FM_Film film;
    int id;
    (void)item;
    out->key = (uint32_t)index;
    out->allowed = true;
    if (!index) {
        copy_text(&out->caption, FM_N("SAME AS STILLS"));
        return;
    }
    if (!film_of(index, &id) || !FM_Films_describe((FM_FilmId)id, &film)) return;
    copy_text(&out->caption, film.label);
    if (film.artwork) out->artwork = (struct FM_Icon){FM_IconKind_ARTWORK, film.artwork};
}
static enum FM_Result write(uint32_t item, int value)
{
    char name[FM_FILMS_IDENTITY] = SAME_AS_STILLS;
    int film;
    (void)item;
    if (FM_Films_movieBlocked() || !film_of(value, &film) ||
        (film >= 0 && !FM_Films_identity((FM_FilmId)film, name)))
        return FM_Result_REJECTED;
    strcpy(movie_film_preferences.film_simulation, name);
    previewed = NONE;
    changed();
    (void)x70_menu_redraw_after_choice_close(&movie_film_item);
    return FM_Result_DONE;
}
/* While the picker is open the focused film is shown, and the saved one comes back when it closes without a choice. */
static enum FM_Result preview(uint32_t item, int value)
{
    int film;
    (void)item;
    if (!film_of(value, &film)) return FM_Result_REJECTED;
    previewed = film;
    preview_changed();
    return FM_Result_DONE;
}
static void preview_end(uint32_t item)
{
    (void)item;
    if (previewed == NONE) return;
    previewed = NONE;
    preview_changed();
}
static int enabled(uint32_t item)
{
    (void)item;
    return !FM_Films_movieBlocked();
}
/* The row's value: the camera's own text for the film where it has one, or the saved name of a film the list lacks. */
void MovieFilm_rowText(struct FM_Text *out)
{
    const FM_FilmMovieRequest *blocked = FM_Films_movieBlocked();
    FM_Film film;
    int option_value = read(0), id;
    if (blocked && blocked->blocked_text) copy_text(out, blocked->blocked_text);
    else if (!option_value) copy_text(out, FM_N("SAME AS STILLS"));
    else if (option_value > 0 && film_of(option_value, &id) && FM_Films_describe((FM_FilmId)id, &film)) {
        copy_text(out, film.label);
        out->resource = film.caption;
    } else copy_text(out, movie_film_preferences.film_simulation);
}

FM_ACTION(movie_film, .label = "FILM SIMULATION", .read = read, .write = write,
          .count = count, .option = option, .enabled = enabled,
          .option_limit = 1 + FM_FILMS_CAPACITY,
          .preview = preview, .preview_end = preview_end, .settings = &movie_film_settings);
FM_MENU(movie_film, VALUE(movie_film, TEXT(MovieFilm_rowText)));
FM_MENU_ATTACH(movie_film, IN(movie));

/* ---- Start and changes. ---- */

static void start(void)
{
    /* The camera's mode entry already publishes the film and submits its parameter request.
     * Do not enqueue a second request inside that transition. */
    (void)FM_Films_requestMovie(&request);
    ready = 1;
}
FM_ON(FM_BootScreenOn, start);
static void films_changed(const struct FM_FilmsChanged *event)
{
    (void)event;
    changed();
}
FM_ON(FM_FilmsChanged, films_changed);
FM_ON(FM_FilmMovieRequestChanged, changed);
FM_ON(FM_FeaturesChanged, changed);

#endif

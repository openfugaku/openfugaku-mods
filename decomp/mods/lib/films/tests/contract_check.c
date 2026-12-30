/* The registry on the synthetic film engine. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fm_event.h"
#include "fm_film_host.h"
#include "fm_films.h"

enum { PROVIA = 0, VELVIA = 3, CLASSIC_NEG = 15, ACROS = 20, SD_CARD_FILM = 40, OTHER_SD_CARD_FILM = 41 };

typedef struct { FM_FilmId id; const char *identity; unsigned int place; bool stills_only, starts_hidden; unsigned int group; } Entry;

static bool describe_entry(const Entry *entries, FM_FilmSource source, unsigned int index, FM_Film *film)
{
    memset(film, 0, sizeof *film);
    film->id = entries[index].id;
    film->source = source;
    film->place = entries[index].place;
    film->stills_only = entries[index].stills_only;
    film->starts_hidden = entries[index].starts_hidden;
    film->group = entries[index].group;
    strcpy(film->identity, entries[index].identity);
    return true;
}

static const Entry stock[] = {
    {PROVIA, "Provia", 0, false, false, 0}, {VELVIA, "Velvia", 1, false, false, 0}, {ACROS, "Acros", 100, true, false, 0}};
static unsigned int stock_count(void) { return 3; }
static bool stock_describe(unsigned int index, FM_Film *film) { return describe_entry(stock, FM_FILMS_STOCK, index, film); }
static FM_FilmSet stock_set = {.source = FM_FILMS_STOCK, .count = stock_count, .describe = stock_describe};

static const Entry sd_card[] = {{SD_CARD_FILM, "Holiday.json", 50, false, false, 0}, {OTHER_SD_CARD_FILM, "Night.json", 50, false, false, 0}};
static unsigned int sd_card_films;
static unsigned int sd_card_count(void) { return sd_card_films; }
static bool sd_card_describe(unsigned int index, FM_Film *film)
{
    return describe_entry(sd_card, FM_FILMS_SD_CARD, index, film);
}
static FM_FilmAnswer sd_card_look(FM_FilmId film, const FM_FilmDevelopment *development, FM_FilmLook *look)
{
    (void)development;
    if (film < SD_CARD_FILM || film >= SD_CARD_FILM + sd_card_films) return FM_FILM_STOCK;
    if (look) *look = (FM_FilmLook){.tag = film, .gain = 512};
    return FM_FILM_ADDED;
}
static FM_FilmSet sd_card_set = {
    .source = FM_FILMS_SD_CARD, .count = sd_card_count, .describe = sd_card_describe, .look = sd_card_look
};

static FM_FilmId setting = VELVIA;
static bool read_setting(FM_FilmId *film) { *film = setting; return true; }
static bool apply_setting(FM_FilmId film) { setting = film; return true; }
static const FM_FilmSetting owner = {.read = read_setting, .apply = apply_setting};

static unsigned int changes, changed_revision, changed_count;
static void films_changed(const struct FM_FilmsChanged *change)
{
    ++changes;
    changed_revision = change->revision;
    /* A subscriber already reads the changed list under the new revision. */
    assert(FM_Films_revision() == change->revision);
    changed_count = FM_Films_count(FM_FILMS_OFFERED);
}
FM_ON(FM_FilmsChanged, films_changed);
static unsigned int movie_changes;
static void movie_changed(void) { ++movie_changes; }
FM_ON(FM_FilmMovieRequestChanged, movie_changed);

/* A film with its filters is one row, and starts hidden. */
enum { MONOCHROME = 7, MONOCHROME_YELLOW = 9 };
static const Entry filters[] = {
    {MONOCHROME, "Monochrome STD", 110, false, true, 1}, {MONOCHROME_YELLOW, "Monochrome Yellow", 111, false, true, 1}};
static unsigned int filter_count(void) { return 2; }
static bool filter_describe(unsigned int index, FM_Film *film) { return describe_entry(filters, FM_FILMS_STOCK, index, film); }
static FM_FilmSet filter_set = {.source = FM_FILMS_STOCK, .count = filter_count, .describe = filter_describe};
static void still_next(const struct FM_FilmStillNext *next) { (void)next; }
FM_ON(FM_FilmStillNext, still_next);
static void live_developing(const struct FM_FilmLiveDeveloping *live) { (void)live; }
FM_ON(FM_FilmLiveDeveloping, live_developing);
static void live_grade(const struct FM_FilmLiveGradeAsked *asked) { (void)asked; }
FM_ON(FM_FilmLiveGradeAsked, live_grade);
static void mode_changed(const struct FM_FilmMovieModeChanged *change) { (void)change; }
FM_ON(FM_FilmMovieModeChanged, mode_changed);

static bool list_is(FM_FilmsView view, const FM_FilmId *films, unsigned int count)
{
    unsigned int i;
    FM_FilmId film;
    for (i = 0; i != count; ++i)
        if (!FM_Films_at(view, i, &film) || film != films[i]) return false;
    return FM_Films_count(view) == count && !FM_Films_at(view, count, &film);
}
#define LIST_IS(view, ...) list_is(view, (const FM_FilmId[]){__VA_ARGS__}, \
                                   sizeof((const FM_FilmId[]){__VA_ARGS__}) / sizeof(FM_FilmId))

static unsigned int develops_as(FM_FilmId film)
{
    const FM_FilmDevelopment still = {.purpose = FM_FILM_STILL, .stored = film};
    return FM_FilmHost_develop(1, &still, 0).film;
}

static bool log_enabled, movie_enabled;
static FM_FilmId movie_wanted = SD_CARD_FILM;
static bool select_log(unsigned int stored, FM_FilmId *film)
{
    assert(stored == VELVIA);
    *film = PROVIA;
    return log_enabled;
}
static bool blocked(void) { return log_enabled; }
static bool select_movie(unsigned int stored, FM_FilmId *film)
{
    assert(stored == VELVIA);
    *film = movie_wanted;
    return movie_enabled;
}
static bool movie_is(bool selected, FM_FilmId expected)
{
    FM_FilmId film = 99;
    return FM_Films_movieFilm(VELVIA, &film) == selected && film == expected;
}

int main(void)
{
    static FM_FilmMovieRequest log = {.priority = 20, .select = select_log, .blocked = blocked};
    static FM_FilmMovieRequest conflict = {.priority = 20, .select = select_movie};
    static FM_FilmMovieRequest movie = {.priority = 10, .select = select_movie};
    char identity[FM_FILMS_IDENTITY];
    unsigned int revision;
    FM_FilmId film;
    FM_Film description;

    /* The registry is the engine's look source from its first set on. */
    assert(FM_Films_provide(&stock_set) == FM_FILMS_DONE && FM_Films_provide(&stock_set) == FM_FILMS_ALREADY);
    assert(!FM_FilmEngine_setLookSource(0) && !changes);
    /* Whoever follows the films hears of what came at startup once, when menus and drawings are loaded. */
    FM_Event_dispatchState(__start_fm_ev_FM_BootBackground, __stop_fm_ev_FM_BootBackground);
    assert(changes == 1 && changed_revision == FM_Films_revision());
    assert(LIST_IS(FM_FILMS_INSTALLED, PROVIA, VELVIA, ACROS));

    /* Unknown is not a default film, and before the SD card has been read it is not yet known. */
    assert(FM_Films_find("velvia", &film) == FM_FILMS_FOUND && film == VELVIA);
    assert(FM_Films_find("ACROS", &film) == FM_FILMS_FOUND && film == ACROS);
    FM_Films_setReady(false);
    assert(!FM_Films_ready() && FM_Films_find("Holiday.json", &film) == FM_FILMS_NOT_YET_KNOWN);
    assert(FM_Films_lookup("Holiday.json") == -1);
    /* A film with a canonical name is known to be absent at once. */
    assert(FM_Films_find("Classic Negative", &film) == FM_FILMS_ABSENT && film == CLASSIC_NEG);

    /* A choice made too early waits for its film and leaves the setting alone. */
    assert(FM_Films_choose("Provia") == FM_FILMS_REFUSED);
    assert(FM_Films_setSetting(&owner) && !FM_Films_setSetting(&(FM_FilmSetting){.read = read_setting}));
    assert(FM_Films_choose("Holiday.json") == FM_FILMS_LATER && setting == VELVIA);

    /* The film arrives: one new revision, announced once the list is complete, and the choice applies. */
    revision = FM_Films_revision();
    changes = 0;
    sd_card_films = 2;
    FM_Films_setReady(true);
    assert(FM_Films_provide(&sd_card_set) == FM_FILMS_DONE);
    assert(changes == 1 && FM_Films_revision() == revision + 1 && changed_count == 5 && setting == SD_CARD_FILM);
    assert(LIST_IS(FM_FILMS_INSTALLED, PROVIA, VELVIA, SD_CARD_FILM, OTHER_SD_CARD_FILM, ACROS));
    assert(FM_Films_find("holiday.JSON", &film) == FM_FILMS_FOUND && film == SD_CARD_FILM);
    assert(FM_Films_find("Absent.json", &film) == FM_FILMS_ABSENT);
    assert(FM_Films_identity(SD_CARD_FILM, identity) && !strcmp(identity, "Holiday.json"));
    assert(FM_Films_describe(SD_CARD_FILM, &description) && description.source == FM_FILMS_SD_CARD);
    assert(develops_as(SD_CARD_FILM) == SD_CARD_FILM);

    /* Hidden films leave the offered list only; their substitute develops for them if it is installed. */
    changes = 0;
    assert(FM_Films_substitute(VELVIA, SD_CARD_FILM) == FM_FILMS_DONE);
    assert(FM_Films_hide(VELVIA, true) == FM_FILMS_DONE && FM_Films_hide(VELVIA, true) == FM_FILMS_ALREADY);
    assert(changes == 1 && FM_Films_hidden(VELVIA));
    assert(LIST_IS(FM_FILMS_OFFERED, PROVIA, SD_CARD_FILM, OTHER_SD_CARD_FILM, ACROS));
    /* The list for movies also leaves out what movies cannot develop. */
    assert(LIST_IS(FM_FILMS_FOR_MOVIES, PROVIA, SD_CARD_FILM, OTHER_SD_CARD_FILM));
    assert(FM_Films_count(FM_FILMS_INSTALLED) == 5);
    assert(develops_as(VELVIA) == SD_CARD_FILM);
    setting = VELVIA;
    assert(FM_Films_chosen(&film) && film == VELVIA && FM_Films_inEffect(&film) && film == SD_CARD_FILM);
    FM_Films_suspendHiding(true);
    assert(!FM_Films_hidden(VELVIA) && FM_Films_count(FM_FILMS_OFFERED) == 5 && develops_as(VELVIA) == VELVIA);
    FM_Films_suspendHiding(false);
    assert(FM_Films_hide(VELVIA, false) == FM_FILMS_DONE && develops_as(VELVIA) == VELVIA);

    /* The highest movie priority that answers wins, whatever the order of registration. */
    assert(movie_is(false, VELVIA) && !FM_Films_movieBlocked());
    assert(FM_Films_requestMovie(&log) == FM_FILMS_DONE && FM_Films_requestMovie(&log) == FM_FILMS_REFUSED);
    assert(FM_Films_requestMovie(&conflict) == FM_FILMS_REFUSED && FM_Films_requestMovie(&movie) == FM_FILMS_DONE);
    log_enabled = movie_enabled = true;
    FM_Films_movieRequestChanged();
    assert(movie_changes == 1 && FM_Films_movieBlocked() == &log && movie_is(true, PROVIA));
    log_enabled = false;
    assert(!FM_Films_movieBlocked() && movie_is(true, SD_CARD_FILM));

    /* The SD card is taken out: its films stop developing at once, and a movie falls back to PROVIA. */
    assert(FM_Films_withdraw(&sd_card_set) == FM_FILMS_DONE);
    assert(FM_Films_withdraw(&sd_card_set) == FM_FILMS_REFUSED);
    assert(LIST_IS(FM_FILMS_INSTALLED, PROVIA, VELVIA, ACROS));
    assert(FM_FilmHost_develop(2, &(FM_FilmDevelopment){.stored = SD_CARD_FILM}, 0).answer == FM_FILM_STOCK);
    assert(movie_is(true, PROVIA));
    movie_enabled = false;
    assert(movie_is(false, VELVIA));

    /* The last film offered stays. */
    assert(FM_Films_hide(PROVIA, true) == FM_FILMS_DONE && FM_Films_hide(ACROS, true) == FM_FILMS_DONE);
    assert(FM_Films_hide(VELVIA, true) == FM_FILMS_REFUSED && !FM_Films_hidden(VELVIA));
    assert(!FM_Films_canHide(VELVIA) && FM_Films_canHide(PROVIA));

    /* A group is one row, hidden and shown as a whole. */
    unsigned int set[FM_FILMS_ID_LIMIT / 32] = {0};
    FM_Films_setHidden(set);
    assert(FM_Films_provide(&filter_set) == FM_FILMS_DONE);
    assert(LIST_IS(FM_FILMS_ROWS, PROVIA, VELVIA, ACROS, MONOCHROME));
    assert(FM_Films_hide(MONOCHROME_YELLOW, true) == FM_FILMS_DONE && FM_Films_hidden(MONOCHROME));
    assert(LIST_IS(FM_FILMS_OFFERED, PROVIA, VELVIA, ACROS));
    /* Another camera hid one of the filters: the row is shown, and SHOW shows them all. */
    set[0] = 1u << MONOCHROME_YELLOW;
    changes = 0;
    FM_Films_setHidden(set);
    assert(changes == 1 && !FM_Films_rowHidden(MONOCHROME) && FM_Films_hidden(MONOCHROME_YELLOW));
    assert(FM_Films_hide(MONOCHROME, false) == FM_FILMS_DONE && !FM_Films_hidden(MONOCHROME_YELLOW));
    assert(FM_Films_hide(MONOCHROME, false) == FM_FILMS_ALREADY);

    /* Without a saved set the films that start hidden are, and an edit starts from them. */
    FM_Films_setHidden(0);
    assert(!FM_Films_hiddenSet(set) && set[0] == (1u << MONOCHROME | 1u << MONOCHROME_YELLOW));
    assert(LIST_IS(FM_FILMS_OFFERED, PROVIA, VELVIA, ACROS) && FM_Films_rowHidden(MONOCHROME));
    assert(FM_Films_hide(VELVIA, true) == FM_FILMS_DONE && FM_Films_hiddenSet(set) &&
           set[0] == (1u << MONOCHROME | 1u << MONOCHROME_YELLOW | 1u << VELVIA));

    /* A set that hides everything keeps one film, and films that are not installed stay in it. */
    memset(set, 0xff, sizeof set);
    FM_Films_setHidden(set);
    assert(LIST_IS(FM_FILMS_OFFERED, PROVIA) && LIST_IS(FM_FILMS_FOR_MOVIES, PROVIA));
    assert(FM_Films_hide(VELVIA, false) == FM_FILMS_DONE && LIST_IS(FM_FILMS_OFFERED, VELVIA));
    assert(FM_Films_hiddenSet(set) && set[OTHER_SD_CARD_FILM / 32] == ~0u);
    return 0;
}

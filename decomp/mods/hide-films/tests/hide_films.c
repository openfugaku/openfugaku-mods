/* HIDE FILMS over the real registry: its rows, its choices and the saved set. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "../hide_films.c"
#include "x70_json.h"
#include "fm_film_host.h"

enum { PROVIA = 0, VELVIA = 3, SEPIA = 5, MONOCHROME = 7, MONOCHROME_RED = 8, SD_CARD_FILM = 205 };

static unsigned int redraws;
void x70_menu_redraw(void) { ++redraws; }
FM_ActionId FM_Action_find(const char *name) { return strcmp(name, "hide_films_film") ? FM_ACTION_NONE : 0x4001; }
int x70_settings_start(struct x70_settings_file *file, int period) { (void)period; return file != &film_visibility_settings; }
int x70_settings_register(struct x70_settings_file *file, int early) { (void)early; return file != &film_visibility_settings; }

static const FM_Film films[] = {
    {.id = PROVIA, .place = 0, .label = "Provia", .row = "PROVIA/STANDARD"},
    {.id = VELVIA, .place = 1, .label = "Velvia"},
    {.id = MONOCHROME, .place = 2, .label = "Monochrome STD", .row = "MONOCHROME", .group = 1, .starts_hidden = true},
    {.id = MONOCHROME_RED, .place = 3, .label = "Monochrome Red", .row = "MONOCHROME", .group = 1, .starts_hidden = true},
    {.id = SEPIA, .place = 4, .label = "Sepia", .starts_hidden = true},
    {.id = SD_CARD_FILM, .place = 5, .label = "Warm"},
};
static unsigned int film_count = 6;
static unsigned int set_count(void) { return film_count; }
static bool set_describe(unsigned int index, FM_Film *film) { *film = films[index]; return true; }
static FM_FilmSet set = {.count = set_count, .describe = set_describe};

static void film_still_next(const struct FM_FilmStillNext *next) { (void)next; }
FM_ON(FM_FilmStillNext, film_still_next);
static void live_developing(const struct FM_FilmLiveDeveloping *live) { (void)live; }
FM_ON(FM_FilmLiveDeveloping, live_developing);
static void live_grade(const struct FM_FilmLiveGradeAsked *asked) { (void)asked; }
FM_ON(FM_FilmLiveGradeAsked, live_grade);
static void movie_request(void) {}
FM_ON(FM_FilmMovieRequestChanged, movie_request);
static void mode_changed(const struct FM_FilmMovieModeChanged *change) { (void)change; }
FM_ON(FM_FilmMovieModeChanged, mode_changed);
static unsigned int changes;
static void films_changed(const struct FM_FilmsChanged *event) { (void)event; ++changes; }
FM_ON(FM_FilmsChanged, films_changed);

static void saved_as(const char *expected)
{
    char text[256];
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
    assert(encode(&writer) == 0 && x70_json_finish(&writer) > 0);
    if (strcmp(text, expected)) printf("saved %s\n", text);
    assert(!strcmp(text, expected));
}
static int load(const char *text) { return decode(text, (int)strlen(text)); }
static int row_is(int index, const char *label, const char *value)
{
    struct FM_MenuNode node = {0};
    HideFilms_rowNode(HideFilms_item(0, index), &node);
    return node.status == FM_MenuStatus_ENABLED && node.action == 0x4001 && !strcmp(node.label.utf8, label) &&
           !strcmp(node.value.utf8, value);
}

int main(void)
{
    const uint32_t monochrome = MONOCHROME + 1, sd_card = SD_CARD_FILM + 1;
    struct FM_ActionOption choice = {0};
    struct FM_MenuNode node = {0};

    /* Until the saved set is read, every film is listed. */
    assert(FM_Films_provide(&set) == FM_FILMS_DONE);
    FM_Event_dispatchState(__start_fm_ev_FM_BootBackground, __stop_fm_ev_FM_BootBackground);
    assert(HideFilms_count(0) == 5 && HideFilms_item(0, 5) == 0);
    assert(row_is(0, "PROVIA/STANDARD", "SHOW") && row_is(2, "MONOCHROME", "SHOW") && row_is(4, "Warm", "SHOW"));

    /* Without a saved set some films start hidden, and nothing is written for it. */
    assert(load("{}") == 1 && row_is(2, "MONOCHROME", "HIDE") && row_is(3, "Sepia", "HIDE") && row_is(1, "Velvia", "SHOW"));
    saved_as("{}");

    /* A row hides and shows all its films, and saves them. */
    changes = 0;
    assert(write(monochrome, 0) == FM_Result_DONE && read(monochrome) == 0 && redraws == 1 && changes == 1);
    assert(write(VELVIA + 1, 1) == FM_Result_DONE && read(VELVIA + 1) == 1);
    saved_as("{\"hidden\":[3,5]}");
    assert(write(monochrome, 1) == FM_Result_DONE);
    saved_as("{\"hidden\":[3,5,7,8]}");

    /* An SD card film that is out keeps its choice, and has no row. */
    assert(write(sd_card, 1) == FM_Result_DONE);
    film_count = 5;
    FM_Films_publish();
    HideFilms_rowNode(sd_card, &node);
    assert(HideFilms_count(0) == 4 && node.status == FM_MenuStatus_HIDDEN);
    saved_as("{\"hidden\":[3,5,7,8,205]}");

    /* The last film shown stays. */
    option(PROVIA + 1, 1, &choice);
    assert(!strcmp(choice.caption.utf8, "HIDE") && !choice.allowed && write(PROVIA + 1, 1) == FM_Result_REJECTED);
    option(monochrome, 1, &choice);
    assert(choice.allowed);

    /* What another camera saved is kept: ids this one does not have and one filter of a row. */
    assert(load("{\"hidden\":[8,17,240,999]}") == 1 && row_is(2, "MONOCHROME", "SHOW"));
    saved_as("{\"hidden\":[8,17,240,999]}");

    /* Hidden in HIDE FEATURES: every film is listed and the set is kept. */
    assert(load("{\"hidden\":[3]}") == 1 && FM_Films_hidden(VELVIA));
    feature_hidden = 1;
    features_changed();
    assert(!FM_Films_hidden(VELVIA) && read(VELVIA + 1) == 1);
    saved_as("{\"hidden\":[3]}");
    feature_hidden = 0;
    features_changed();
    assert(FM_Films_hidden(VELVIA));

    static const char *const invalid[] = {
        "{\"hidden\":[3,3]}", "{\"hidden\":[999,999]}", "{\"hidden\":[-1]}", "{\"hidden\":[70000]}",
        "{\"hidden\":[\"velvia\"]}", "{\"hidden\":3}", "{\"visible\":[]}", "[]",
    };
    for (unsigned int i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) assert(load(invalid[i]) == -22);
    saved_as("{\"hidden\":[3]}");
    return 0;
}

/* CARD FILMS: the films of the SD card's FUJIMOD/FILMS join the camera's film
 * lists (README.md). */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_film_files.h"
#include "fm_film_records.h"
#include "card_films_assets.h"

/* Built-in films (README "Built-in films"): the documents in builtin/,
 * compiled from the same files the optional SD card folders shipped, under
 * their numbers and file names. */
static const struct FM_FilmBuiltInText built_ins[] = {
    {"213LEICA.JSN", card_films_leica_x, CARD_FILMS_LEICA_X_SIZE},
};

static void enroll(void)
{
    FM_FilmFiles_addBuiltIns(built_ins, sizeof built_ins / sizeof built_ins[0]);
    if (!FM_FEATURE_HIDDEN()) FM_FilmRecords_offer(true);
}
FM_ON(FM_BootSettings, enroll);

/* Hidden: no SD card films in any list. */
static void features_changed(void) { FM_FilmRecords_offer(!FM_FEATURE_HIDDEN()); }
FM_ON(FM_FeaturesChanged, features_changed);
FM_FEATURE("CARD FILMS");

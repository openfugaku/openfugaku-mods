/* The film simulations of later cameras, among the camera's own (README.md). */
#include "fm_built_in_films.h"
#include "fm_event.h"
#include "fm_features.h"

FM_FEATURE("FILM SIMULATIONS");

static void start(void)
{
    if (!FM_FEATURE_HIDDEN()) FM_BuiltInFilms_start();
}
FM_ON(FM_BootSettings, start);

/* Hidden: the camera's own films only. */
static void features_changed(void) { FM_BuiltInFilms_offer(!FM_FEATURE_HIDDEN()); }
FM_ON(FM_FeaturesChanged, features_changed);

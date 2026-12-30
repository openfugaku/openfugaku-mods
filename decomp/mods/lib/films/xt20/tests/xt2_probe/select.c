/* The look source of test_xt2_processing.py: stored film 0 (PROVIA) takes Classic Neg. */
#include "fm_event.h"
#include "fm_film_engine.h"
#include "film_cards_xpp.h"
#include "target/fm_film_look.h"
#include "fm_arm32_runtime.h"  /* film-recipe uses the ARM integer-to-float helper. */

static FM_FilmAnswer look(const FM_FilmDevelopment *development, FM_FilmId *film, FM_FilmLook *out)
{
    *film = development->stored;
    if (development->stored != 0) return FM_FILM_STOCK;
    *film = 15;
    if (out) *out = (FM_FilmLook){.recipe = xt20_film_recipes[1], .active = 2};
    return FM_FILM_ADDED;
}
static void start(void) { (void)FM_FilmEngine_setLookSource(look); }
FM_ON(FM_BootSettings, start);

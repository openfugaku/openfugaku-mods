/* A generation without a located film stage says no to everything. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include "fm_event.h"
#include "../include/fm_film_still.h"
#include "target/fm_film_look.h"

static void still_next(const struct FM_FilmStillNext *next) { (void)next; }
FM_ON(FM_FilmStillNext, still_next);
static void mode_changed(const struct FM_FilmMovieModeChanged *change) { (void)change; }
FM_ON(FM_FilmMovieModeChanged, mode_changed);
static void live_developing(const struct FM_FilmLiveDeveloping *live) { (void)live; }
FM_ON(FM_FilmLiveDeveloping, live_developing);
static void live_grade(const struct FM_FilmLiveGradeAsked *asked) { (void)asked; }
FM_ON(FM_FilmLiveGradeAsked, live_grade);

int main(void)
{
    static const FM_FilmLook look;
    FM_FilmStill still = {.film = 7};
    FM_FilmId film;
    int capability;
    for (capability = FM_FILM_CAN_BRACKET; capability <= FM_FILM_CAN_RECORD_STILLS; ++capability)
        assert(!FM_FilmEngine_supports((FM_FilmCapability)capability));
    assert(FM_FilmEngine_develops(&look) == FM_FILM_DEVELOPS_NONE);
    assert(FM_FilmEngine_refresh(0) == FM_FILM_REFRESH_UNKNOWN);
    assert(!FM_FilmEngine_preview(0, &look));
    assert(!FM_FilmConversion_set(1) && !FM_FilmConversion_film(&film));
    assert(!FM_FilmStill_read(&(FM_StillShot){.picture_id = 1}, &still) && !FM_FilmStill_readForMetadata(&still));
    assert(still.film == 7);
    return 0;
}

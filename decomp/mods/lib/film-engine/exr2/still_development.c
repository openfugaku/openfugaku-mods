/* The still chain asks for the development behind the picture it is offered. */
#include "fm_still_run_events.h"
#include "include/fm_film_exr2.h"

static void describe(const struct FM_StillDevelopmentAsked *asked)
{
    static const struct film_still_record *record;
    FM_StillShot *shot = asked->shot;
    /* A second encode of the same pixels keeps the record of the first. */
    if (!shot->encoded_again)
        record = film_still_encode(asked->stage);
    if (!record)
        return;
    shot->film = &record->still.film;
    shot->development = record;
    shot->output_space = record->still.color_space == FM_FILM_ADOBE_RGB ? FM_STILL_ADOBE_RGB : FM_STILL_SRGB;
    shot->encoding = record->still.codes == FM_FILM_CODES_FINAL ? shot->output_space : FM_STILL_ADOBE_RGB;
}
FM_ON(FM_StillDevelopmentAsked, describe);

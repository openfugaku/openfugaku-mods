#include "x70mod.h"
#include "include/fm_film_exr2.h"
#include "fm_still_film.h"

/* The photo whose passes run, and four developed ahead of it (FILM SIMULATION BKT on the X-E2S 1.11 develops two
 * before the first encode). A stage's next development replaces its last, so frames that never encode do not pile
 * up. The oldest record makes room, never the one the passes are reading. */
#define RECORDS 5u
X70_SHARED static struct film_still_record records[RECORDS];
X70_SHARED static const struct film_still_record *volatile current;
X70_SHARED const void *volatile film_still_maker_stage;
X70_SHARED static unsigned int developments;
X70_SHARED volatile unsigned int film_still_missing;

__attribute__((noinline)) static const struct film_still_record *find(const void *stage)
{
    const struct film_still_record *record;
    if (stage)
        for (record = records; record != records + RECORDS; ++record)
            if (record->stage == stage)
                return record;
    return 0;
}

struct film_still_record *film_still_record_open(const void *stage)
{
    struct film_still_record *open = 0, *record;
    for (record = records; record != records + RECORDS; ++record) {
        if (record->stage == stage)
            record->stage = 0;
        if (!record->stage)
            record->order = 0;
        if (record != current && (!open || record->order < open->order))
            open = record;
    }
    open->stage = 0;
    open->order = ++developments;
    __sync_synchronize();
    return open;
}

const struct film_still_record *film_still_encode(const void *stage)
{
    const struct film_still_record *record = find(stage ? stage : film_still_maker_stage);
    if (!record)
        ++film_still_missing;
    current = record;
    __sync_synchronize();
    return record;
}

bool FM_FilmStill_read(const FM_StillShot *shot, FM_FilmStill *still)
{
    const struct film_still_record *record = shot->development;
    if (!record)
        return false;
    *still = record->still;
    return true;
}

bool FM_FilmStill_readForMetadata(FM_FilmStill *still)
{
    const struct film_still_record *record = find(film_still_maker_stage);
    if (!record)
        return false;
    *still = record->still;
    return true;
}

/* A film whose stage is ACROS's writes gray unless MONOCHROMATIC COLOR toned
 * it. An added film's still holds working codes at either COLOR SPACE until
 * they are converted; a stock film's stage renders Adobe RGB itself, so at
 * Adobe RGB its picture holds the same codes. */
static void answer_film(const struct FM_StillFilmAsked *asked)
{
    enum { FIRST_ADDED = 14 };          /* lib/films: the camera's own films are below */
    if (!asked->shot) {
        asked->film->film = film_capture_selected;
        return;
    }
    const struct film_still_record *record = asked->shot->development;
    if (!record)
        return;
    const FM_FilmStill *still = &record->still;
    *asked->film = (FM_StillFilm){
        .recorded = true,
        .film = still->chosen,
        .gray = still->monochrome_detail && !still->toned,
        .working_codes = still->codes != FM_FILM_CODES_FINAL ||
                         (still->color_space == FM_FILM_ADOBE_RGB && still->film < FIRST_ADDED),
    };
}
FM_ON(FM_StillFilmAsked, answer_film);

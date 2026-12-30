/* What every film engine promises, on the synthetic one. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include "fm_event.h"
#include "fm_film_host.h"

static void boot(void)
{
    const FM_Subscriber *subscriber;
    for (subscriber = __start_fm_ev_FM_BootScreenOn; subscriber != __stop_fm_ev_FM_BootScreenOn; ++subscriber)
        subscriber->handler();
}

enum { STOCK_FILM = 3, ADDED = 15, BUSY = 24, MOVIE = 18 };
static FM_FilmLook added = {.tag = 1, .gain = 100};
static bool movie_chosen;

static FM_FilmAnswer looks(const FM_FilmDevelopment *development, FM_FilmId *film, FM_FilmLook *look)
{
    *film = development->bracket == 2 ? ADDED : development->stored;
    if (*film == BUSY) return FM_FILM_BUSY;
    if (*film != ADDED) return FM_FILM_STOCK;
    if (look) *look = added;
    return FM_FILM_ADDED;
}
static FM_FilmAnswer other(const FM_FilmDevelopment *development, FM_FilmId *film, FM_FilmLook *look)
{
    (void)development; (void)film; (void)look;
    return FM_FILM_STOCK;
}
static bool movie(unsigned int stored, FM_FilmId *film)
{
    (void)stored;
    if (movie_chosen) *film = MOVIE;
    return movie_chosen;
}

/* Declared out of order: 10 doubles, then 20 adds one. */
static void add_one(const FM_FilmStageEdit *edit) { ++*edit->gain; }
static void twice(const FM_FilmStageEdit *edit) { *edit->gain = (unsigned short)(*edit->gain * 2); }
static void tone(const FM_FilmStageEdit *edit) { if (edit->added) edit->levels->toned = true; }
FM_FILM_CONTRIBUTION(last, FM_FILM_STAGE_GAIN, FM_FILM_ORDER_RANGE, add_one);
FM_FILM_CONTRIBUTION(first, FM_FILM_STAGE_GAIN, FM_FILM_ORDER_TONE, twice);
FM_FILM_CONTRIBUTION(levels, FM_FILM_STAGE_LEVELS, FM_FILM_ORDER_TONING, tone);

static unsigned int modes;
static void mode_changed(const struct FM_FilmMovieModeChanged *change)
{
    ++modes;
    /* The film of the new mode is published before the notice. */
    assert(!change->movie || FM_FilmHost_movieFilm() == MOVIE);
}
FM_ON(FM_FilmMovieModeChanged, mode_changed);
static void still_next(const struct FM_FilmStillNext *next) { (void)next; }
FM_ON(FM_FilmStillNext, still_next);
static void live_developing(const struct FM_FilmLiveDeveloping *live) { (void)live; }
FM_ON(FM_FilmLiveDeveloping, live_developing);
static void live_grade(const struct FM_FilmLiveGradeAsked *asked) { (void)asked; }
FM_ON(FM_FilmLiveGradeAsked, live_grade);

static void owner_edits(void) { added.tag = 2; added.gain = 999; }

static bool record_of(unsigned long picture, FM_FilmStill *still)
{
    return FM_FilmStill_read(&(FM_StillShot){.picture_id = picture}, still);
}

int main(void)
{
    FM_FilmDevelopment still = {.purpose = FM_FILM_STILL, .stored = ADDED};
    FM_FilmHostPicture picture;
    FM_FilmStill record = {.film = 77};
    FM_FilmId film;

    /* Without a source every film is the camera's own. */
    assert(FM_FilmHost_develop(9, &still, 0).answer == FM_FILM_STOCK);

    boot();
    assert(!FM_FilmEngine_setLookSource(0));
    assert(FM_FilmEngine_setLookSource(looks) && !FM_FilmEngine_setLookSource(other));

    /* The look is copied when the development starts, and contributions run in order on the engine's copy. */
    picture = FM_FilmHost_develop(1, &still, owner_edits);
    assert(picture.answer == FM_FILM_ADDED && picture.film == ADDED && picture.tag == 1);
    assert(picture.gain == 100 * 2 + 1 && added.gain == 999);
    assert(FM_FilmHost_develop(2, &still, 0).tag == 2);

    /* Stock and busy films develop with the camera's look; contributions apply to every film. */
    still.stored = STOCK_FILM;
    picture = FM_FilmHost_develop(3, &still, 0);
    assert(picture.answer == FM_FILM_STOCK && picture.tag == 0 && picture.gain == 512 * 2 + 1);
    still.stored = BUSY;
    picture = FM_FilmHost_develop(4, &still, 0);
    assert(picture.answer == FM_FILM_BUSY && picture.film == BUSY && picture.tag == 0);

    /* A record is found by its own picture, as often as it is asked for, and no other answers for it. */
    assert(record_of(2, &record) && record.film == ADDED && record.toned);
    assert(record_of(3, &record) && record.film == STOCK_FILM && !record.toned);
    assert(record_of(2, &record) && record.film == ADDED);
    record.film = 77;
    assert(!record_of(9, &record) && !record_of(50, &record) && record.film == 77);
    FM_FilmHost_writeMetadata(3);
    assert(FM_FilmStill_readForMetadata(&record) && record.film == STOCK_FILM);
    FM_FilmHost_writeMetadata(50);
    assert(!FM_FilmStill_readForMetadata(&record));

    /* A bracket frame asks with its ordinal. */
    assert(FM_FilmHost_develop(5, &(FM_FilmDevelopment){.stored = STOCK_FILM, .bracket = 2}, 0).film == ADDED);

    /* A preview stands in for its own film only, until it is withdrawn. */
    still.stored = ADDED;
    assert(FM_FilmEngine_preview(ADDED, &(FM_FilmLook){.tag = 5, .gain = 1}));
    assert(FM_FilmHost_develop(6, &still, 0).tag == 5);
    assert(FM_FilmHost_develop(7, &(FM_FilmDevelopment){.stored = STOCK_FILM}, 0).tag == 0);
    FM_FilmEngine_endPreview();
    assert(FM_FilmHost_develop(8, &still, 0).tag == 2);

    /* The movie film is asked for in movie mode only. */
    assert(!FM_FilmEngine_askMovie(STOCK_FILM, &film) && film == STOCK_FILM);
    assert(FM_FilmEngine_setMovieSource(movie) && !FM_FilmEngine_setMovieSource(movie));
    movie_chosen = true;
    FM_FilmEngine_refreshMovie();
    assert(FM_FilmHost_movieFilm() == 0);
    FM_FilmHost_setMovieMode(true);
    FM_FilmHost_setMovieMode(false);
    assert(modes == 2);

    /* The conversion's film lasts until it is cleared. */
    assert(!FM_FilmConversion_film(&film));
    assert(FM_FilmConversion_set(ADDED) && FM_FilmConversion_film(&film) && film == ADDED);
    FM_FilmConversion_clear();
    assert(!FM_FilmConversion_film(&film));
    return 0;
}

#undef NDEBUG
/* Each photo's passes and MakerNote read the film it was developed with, in every order the cameras develop,
 * process and save (traced in the emulator on X70 1.10 and X-E2S 1.11). */
#include <assert.h>
#include <string.h>

#include <stdint.h>

#include "../include/fm_film_exr2.h"

struct photo {
    unsigned int film, selected, acros, iso_class, noise_reduction, color, adobe_rgb, working, toned, row;
};
/* Every value differs between the three. VELVIA's film option is stock's filter code, not its film. */
static const struct photo ACROS = {20, 20, 1, 3, 2, 2, 0, 1, 0, 5};
static const struct photo VELVIA = {0, 3, 0, 5, 4, 8, 1, 0, 1, 0};
static const struct photo REALA_ACE = {18, 18, 0, 7, 0, 6, 0, 1, 0, 9};
static char stages[8];

static const struct film_still_record *encoded;
volatile unsigned int film_capture_selected;      /* develop.c: the film of the MakerNote last written */

static FM_FilmStill still_of(const struct photo *photo)
{
    return (FM_FilmStill){
        .chosen = photo->selected, .film = photo->film, .monochrome_detail = photo->acros, .toned = photo->toned,
        .iso_class = photo->iso_class, .noise_reduction = photo->noise_reduction, .color_level = photo->color,
        .color_space = photo->adobe_rgb ? FM_FILM_ADOBE_RGB : FM_FILM_SRGB,
        .codes = photo->working ? FM_FILM_CODES_TO_SRGB : FM_FILM_CODES_FINAL,
    };
}

static void develop(const void *stage, const struct photo *photo)
{
    struct film_still_record *record = film_still_record_open(stage);
    memset(&record->gain, 0, sizeof record->gain);
    record->still = still_of(photo);
    record->gain.row = (unsigned char)photo->row;
    record->still.gain = photo->row ? &record->gain : 0;
    film_still_record_file(record, stage);
}

static void matches(const FM_FilmStill *still, const struct photo *photo)
{
    assert(still->chosen == photo->selected && still->film == photo->film && still->color_level == photo->color);
    assert(still->monochrome_detail == photo->acros && still->toned == photo->toned);
    assert(still->iso_class == photo->iso_class && still->noise_reduction == photo->noise_reduction);
    assert(still->color_space == (photo->adobe_rgb ? FM_FILM_ADOBE_RGB : FM_FILM_SRGB));
    assert(still->codes == (photo->working ? FM_FILM_CODES_TO_SRGB : FM_FILM_CODES_FINAL));
}

static void encode(const void *stage) { encoded = film_still_encode(stage); }

/* Every value a pass can read, of the photo whose development it is offered. */
static void passes_read(const struct photo *photo)
{
    FM_FilmStill still;
    assert(FM_FilmStill_read(&(FM_StillShot){.development = encoded}, &still));
    matches(&still, photo);
    assert(photo->row ? still.gain && still.gain->row == photo->row : !still.gain);
}

static void maker_reads(const struct photo *photo)
{
    FM_FilmStill still;
    assert(FM_FilmStill_readForMetadata(&still));
    matches(&still, photo);
}

static void nothing_read(void)
{
    FM_FilmStill still = {.film = 77};
    assert(!encoded && !FM_FilmStill_read(&(FM_StillShot){.development = encoded}, &still) && still.film == 77);
}

/* X-E2S: the MakerNote, then the passes at the primary encode. */
static void save(const void *stage, const struct photo *photo)
{
    film_still_maker_stage = stage;
    maker_reads(photo);
    encode(0);
    passes_read(photo);
}

int main(void)
{
    unsigned int i;

    encode(&stages[0]);
    nothing_read();
    assert(film_still_missing == 1);

    /* FILM SIMULATION BKT on the X-E2S: two developments before the first encode. */
    develop(&stages[0], &ACROS);
    develop(&stages[1], &VELVIA);
    save(&stages[0], &ACROS);
    save(&stages[1], &VELVIA);
    develop(&stages[2], &REALA_ACE);
    save(&stages[2], &REALA_ACE);

    /* Two frames of one film, then another, all before the first encode. */
    develop(&stages[0], &ACROS);
    develop(&stages[1], &ACROS);
    develop(&stages[2], &VELVIA);
    save(&stages[0], &ACROS);
    save(&stages[1], &ACROS);
    save(&stages[2], &VELVIA);

    /* The X70's bracket: the passes follow the development, and a frame's MakerNote is written while the next
     * frame's passes run. */
    develop(&stages[0], &ACROS);
    encode(&stages[0]);
    passes_read(&ACROS);
    develop(&stages[1], &VELVIA);
    encode(&stages[1]);
    film_still_maker_stage = &stages[0];
    maker_reads(&ACROS);
    passes_read(&VELVIA);
    film_still_maker_stage = &stages[1];
    maker_reads(&VELVIA);

    /* A stage developed again before its passes (RAW CONVERSION's preview), then a new film on it. */
    develop(&stages[0], &ACROS);
    develop(&stages[0], &ACROS);
    encode(&stages[0]);
    develop(&stages[0], &REALA_ACE);
    passes_read(&ACROS);
    encode(&stages[0]);
    passes_read(&REALA_ACE);

    /* VELVIA, REALA ACE, VELVIA on two alternating stages, as single shots and a CONTINUOUS burst use them: a reused
     * stage never answers with the photo it held before. */
    for (i = 0; i != 3; ++i) {
        const struct photo *photo = i == 1 ? &REALA_ACE : &VELVIA;
        develop(&stages[i & 1], photo);
        encode(&stages[i & 1]);
        passes_read(photo);
        film_still_maker_stage = &stages[i & 1];
        maker_reads(photo);
    }
    develop(&stages[0], &REALA_ACE);
    encode(&stages[0]);

    /* Developments running ahead never touch the record the passes read. */
    for (i = 1; i != 8; ++i)
        develop(&stages[i], &VELVIA);
    passes_read(&REALA_ACE);

    /* A photo whose record is gone gets none, not another photo's. */
    encode(&stages[1]);
    nothing_read();
    assert(film_still_missing == 2);
    return 0;
}

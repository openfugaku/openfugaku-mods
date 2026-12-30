/* The film of a RAW CONVERSION.
 *
 * Stock keeps a conversion's film as a color code; playback_display_convert_properties maps it back to the native
 * film for development and the MakerNote. An added film is PROVIA's color code there, with its film value kept
 * here, and replaces the converted property. RAW CONVERSION opens on the film the RAF was shot with: stock reads
 * an added film's MakerNote FilmMode (develop.c film_metadata) as PROVIA, and this restores it. */
#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "api.h"
#include "x70mod.h"
#include "x70_makernote.h"
#include "x70_makernote_short.h"
#include "fm_raw_conversion.h"
#include "../include/fm_film_exr2.h"

#define PROPERTY_FORMAT 0x7cc           /* playback_property_state.format */

extern unsigned char playback_property_state[];
void playback_display_convert_properties(void);

/* The conversion's added film, or 0 for a stock film. Read by core 1 (x70_stock_override_current, a still stage):
 * uncached. */
X70_SHARED static volatile unsigned int added_film;
static X70_SHARED volatile unsigned int editor_film;

static int added(unsigned int value)
{
    FM_FilmId film;
    return value && FM_FilmExr2_lookOf(value, &film, 0) != FM_FILM_STOCK && film == value;
}

bool FM_FilmExr2_convertsRaw(void)
{
    return true;
}

void FM_FilmExr2_convertWith(FM_FilmId film)
{
    editor_film = film;
}

bool FM_FilmConversion_film(FM_FilmId *film)
{
    unsigned int value = added_film;
    /* Core 1 asks too: this reads nothing cached. The properties below drop a film that has gone. */
    if (!value)
        return false;
    *film = value;
    return true;
}

bool FM_FilmConversion_set(FM_FilmId film)
{
    added_film = added(film) ? film : 0;
    return added_film != 0;
}

void FM_FilmConversion_clear(void)
{
    added_film = 0;
}

/* The converted properties take the added film's native value. */
static void film_raw_publish_properties(const struct MediaPayloadTagSource *status)
{
    unsigned int value = editor_film ? editor_film : added_film;
    if (added(value))
        *(unsigned int *)(playback_property_state + PROPERTY_FORMAT) = value;
    playback_initialize_media_payload_tags(status);
}
FM_HOOK_CALL(playback_display_convert_properties, playback_initialize_media_payload_tags, 1, film_raw_publish_properties);

/* The film of the last image playback parsed, by its MakerNote FilmMode. */
#define MAKER_FILM_MODE 0x1401
#define FILM_VALUES 256
static int parsed_code;
static void read_film(unsigned char *directory, unsigned char *tiff, struct exif_parser *parser, int result)
{
    (void)tiff;
    (void)parser;
    parsed_code = x70_makernote_short_value(directory, result, MAKER_FILM_MODE);
}

static unsigned int film_of(int code)
{
    unsigned int value;
    /* Stock's codes are below the added films' own (0xf100 on). */
    if (code < 0xf100)
        return 0;
    for (value = 1; value != FILM_VALUES; ++value) {
        FM_FilmId film;
        FM_FilmLook look;
        if (FM_FilmExr2_lookOf(value, &film, &look) != FM_FILM_STOCK && film == value && look.maker_code == code)
            return value;
    }
    return 0;
}

static struct x70_makernote_reader maker_reader = {0, read_film};
static void raw_open(const struct FM_RawConversionOpened *event)
{
    (void)event;
    added_film = film_of(parsed_code);
}
FM_ON(FM_RawConversionOpened, raw_open);

X70_SHARED unsigned int film_raw_reader_status;
static void initialize(void)
{
    film_raw_reader_status = (unsigned int)x70_makernote_read(&maker_reader);
}
FM_ON(FM_BootScreenOn, initialize);

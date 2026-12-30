#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "fm_film_raw_state.h"
#include "x70_makernote_short.h"

enum {
    FIRST_KEY = 0x20u,
    ADDED_COUNT = 5u,
    MODE_REC = 3u,
    MODE_PLAY = 4u,
    STILL_RETURN = 0x01d87864u,
    OTHER_CALLER = 0x01d87900u,
};

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void put_entry(uint8_t *buf, uint32_t idx, uint16_t tag, uint16_t type,
                      uint32_t count, uint32_t value)
{
    uint8_t *e = buf + 2u + idx * 12u;
    put_le16(e, tag);
    put_le16(e + 2u, type);
    put_le32(e + 4u, count);
    put_le32(e + 8u, value);
}

int main(void)
{
    struct FM_FilmRawState state;
    uint32_t stock_key = 99u;
    uint32_t identity = 99u;
    uint32_t long_val = 0u;
    uint8_t ifd[64];

    /* Init & null safety. */
    FM_FilmRawState_init(NULL);
    FM_FilmRawState_setAsShot(NULL, 1u);
    FM_FilmRawState_select(NULL, 1u);
    FM_FilmRawState_reset(NULL, 1u, 0u);
    FM_FilmRawState_init(&state);
    assert(state.selected == 0u && state.as_shot == 0u);

    /* Apply added film maps stock_key to PROVIA (0). */
    assert(FM_FilmRawState_apply(&state, FIRST_KEY + 1u, FIRST_KEY, ADDED_COUNT,
                                 FIRST_KEY + 1u, &stock_key) == 1);
    assert(state.selected == FIRST_KEY + 1u);
    assert(stock_key == 0u);

    /* Apply with zero identity clears selection and passes key through. */
    assert(FM_FilmRawState_apply(&state, FIRST_KEY + 1u, FIRST_KEY, ADDED_COUNT,
                                 0u, &stock_key) == 0);
    assert(state.selected == 0u);
    assert(stock_key == FIRST_KEY + 1u);

    /* Apply card-film identity distinct from picker key. */
    assert(FM_FilmRawState_apply(&state, FIRST_KEY + 4u, FIRST_KEY, ADDED_COUNT,
                                 205u, &stock_key) == 1);
    assert(state.selected == 205u && stock_key == 0u);

    /* Apply stock key clears added selection and passes stock key through. */
    assert(FM_FilmRawState_apply(&state, 5u, FIRST_KEY, ADDED_COUNT,
                                 0u, &stock_key) == 0);
    assert(state.selected == 0u && stock_key == 5u);

    /* Out-of-range key clears selection. */
    assert(FM_FilmRawState_apply(&state, FIRST_KEY + ADDED_COUNT, FIRST_KEY, ADDED_COUNT,
                                 FIRST_KEY + ADDED_COUNT, &stock_key) == 0);
    assert(state.selected == 0u && stock_key == FIRST_KEY + ADDED_COUNT);

    /* Reset respects force and keep_settings == 1. */
    FM_FilmRawState_setAsShot(&state, FIRST_KEY + 2u);
    FM_FilmRawState_select(&state, FIRST_KEY + 3u);
    FM_FilmRawState_reset(&state, 0u, 1u);
    assert(state.selected == FIRST_KEY + 3u);
    FM_FilmRawState_reset(&state, 0u, 0u);
    assert(state.selected == FIRST_KEY + 2u);
    FM_FilmRawState_select(&state, FIRST_KEY + 4u);
    FM_FilmRawState_reset(&state, 0u, 2u);
    assert(state.selected == FIRST_KEY + 2u);
    FM_FilmRawState_select(&state, FIRST_KEY + 4u);
    FM_FilmRawState_reset(&state, 1u, 1u);
    assert(state.selected == FIRST_KEY + 2u);

    /* rawStillOverride checks mode, caller, and stored film (PROVIA = 0). */
    FM_FilmRawState_select(&state, FIRST_KEY + 1u);
    assert(FM_FilmRawState_rawStillOverride(&state, MODE_REC, MODE_PLAY,
                                            STILL_RETURN, STILL_RETURN, 0u, &identity) == 0);
    assert(FM_FilmRawState_rawStillOverride(&state, MODE_PLAY, MODE_PLAY,
                                            OTHER_CALLER, STILL_RETURN, 0u, &identity) == 0);
    assert(FM_FilmRawState_rawStillOverride(&state, MODE_PLAY, MODE_PLAY,
                                            STILL_RETURN, STILL_RETURN, 0u, &identity) == 1);
    assert(identity == FIRST_KEY + 1u);
    /* Non-PROVIA stored film still claims the PLAY RAW return path with identity 0. */
    assert(FM_FilmRawState_rawStillOverride(&state, MODE_PLAY, MODE_PLAY,
                                            STILL_RETURN, STILL_RETURN, 2u, &identity) == 1);
    assert(identity == 0u);
    /* Stock choice selected in PLAY also returns 1 with identity 0 (isolating REC). */
    FM_FilmRawState_select(&state, 0u);
    assert(FM_FilmRawState_rawStillOverride(&state, MODE_PLAY, MODE_PLAY,
                                            STILL_RETURN, STILL_RETURN, 0u, &identity) == 1);
    assert(identity == 0u);

    /* x70_makernote_short_value / x70_makernote_long_value + bounds checks. */
    memset(ifd, 0, sizeof(ifd));
    assert(x70_makernote_short_value(NULL, 16, 0x1401u) == -1);
    assert(x70_makernote_short_value(ifd, 1, 0x1401u) == -1);
    put_le16(ifd, 513u);
    assert(x70_makernote_short_value(ifd, (int)sizeof(ifd), 0x1401u) == -1);
    put_le16(ifd, 3u);
    put_entry(ifd, 0u, FM_FILM_RAW_MAKERNOTE_FILM_MODE, X70_MAKERNOTE_SHORT, 1u, 0u);
    put_entry(ifd, 1u, FM_FILM_RAW_MAKERNOTE_TAG, X70_MAKERNOTE_SHORT, 1u,
              FM_FILM_RAW_MAKERNOTE_VERSION | (FIRST_KEY + 3u));
    put_entry(ifd, 2u, 0x1f03u, X70_MAKERNOTE_LONG, 1u, 0x12345678u);
    assert(x70_makernote_short_value(ifd, 2 + 2 * 12, 0x1f05u) == -1);
    assert(x70_makernote_short_value(ifd, 2 + 3 * 12, FM_FILM_RAW_MAKERNOTE_FILM_MODE) == 0);
    assert(x70_makernote_short_value(ifd, 2 + 3 * 12, FM_FILM_RAW_MAKERNOTE_TAG) ==
           (int)(FM_FILM_RAW_MAKERNOTE_VERSION | (FIRST_KEY + 3u)));
    assert(x70_makernote_long_value(ifd, 2 + 3 * 12, 0x1f03u, &long_val) == 1);
    assert(long_val == 0x12345678u);
    assert(x70_makernote_long_value(ifd, 2 + 3 * 12, 0x1f03u, NULL) == 0);

    /* FM_FilmRawState_decodeMakerNote. */
    assert(FM_FilmRawState_decodeMakerNote(NULL, 38u, FIRST_KEY, ADDED_COUNT) == 0u);
    assert(FM_FilmRawState_decodeMakerNote(ifd, 0x80000000u, FIRST_KEY, ADDED_COUNT) == 0u);
    assert(FM_FilmRawState_decodeMakerNote(ifd, 2u + 3u * 12u, FIRST_KEY, ADDED_COUNT) ==
           FIRST_KEY + 3u);
    /* Non-PROVIA FilmMode rejects private tag. */
    put_entry(ifd, 0u, FM_FILM_RAW_MAKERNOTE_FILM_MODE, X70_MAKERNOTE_SHORT, 1u, 0x400u);
    assert(FM_FilmRawState_decodeMakerNote(ifd, 2u + 3u * 12u, FIRST_KEY, ADDED_COUNT) == 0u);
    /* Wrong version byte rejects. */
    put_entry(ifd, 0u, FM_FILM_RAW_MAKERNOTE_FILM_MODE, X70_MAKERNOTE_SHORT, 1u, 0u);
    put_entry(ifd, 1u, FM_FILM_RAW_MAKERNOTE_TAG, X70_MAKERNOTE_SHORT, 1u, 0x2000u | FIRST_KEY);
    assert(FM_FilmRawState_decodeMakerNote(ifd, 2u + 3u * 12u, FIRST_KEY, ADDED_COUNT) == 0u);
    /* Out-of-range key rejects. */
    put_entry(ifd, 1u, FM_FILM_RAW_MAKERNOTE_TAG, X70_MAKERNOTE_SHORT, 1u,
              FM_FILM_RAW_MAKERNOTE_VERSION | (FIRST_KEY + ADDED_COUNT));
    assert(FM_FilmRawState_decodeMakerNote(ifd, 2u + 3u * 12u, FIRST_KEY, ADDED_COUNT) == 0u);
    /* Wrong TIFF type rejects. */
    put_entry(ifd, 1u, FM_FILM_RAW_MAKERNOTE_TAG, X70_MAKERNOTE_LONG, 1u,
              FM_FILM_RAW_MAKERNOTE_VERSION | FIRST_KEY);
    assert(FM_FilmRawState_decodeMakerNote(ifd, 2u + 3u * 12u, FIRST_KEY, ADDED_COUNT) == 0u);
    /* Wrong count rejects. */
    put_entry(ifd, 1u, FM_FILM_RAW_MAKERNOTE_TAG, X70_MAKERNOTE_SHORT, 2u,
              FM_FILM_RAW_MAKERNOTE_VERSION | FIRST_KEY);
    assert(FM_FilmRawState_decodeMakerNote(ifd, 2u + 3u * 12u, FIRST_KEY, ADDED_COUNT) == 0u);

    return 0;
}

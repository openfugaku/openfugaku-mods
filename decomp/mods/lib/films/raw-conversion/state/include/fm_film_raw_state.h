#ifndef FM_FILM_RAW_STATE_H
#define FM_FILM_RAW_STATE_H

#include <stdint.h>

#define FM_FILM_RAW_MAKERNOTE_FILM_MODE 0x1401u
#define FM_FILM_RAW_MAKERNOTE_TAG 0x1f05u
#define FM_FILM_RAW_MAKERNOTE_VERSION 0x1000u

/* Caller-owned session state for added films in playback RAW CONVERSION.
 * ``selected`` and ``as_shot`` hold body film identities (0 means none / stock). */
struct FM_FilmRawState {
    uint32_t selected;
    uint32_t as_shot;
};

void FM_FilmRawState_init(struct FM_FilmRawState *state);
void FM_FilmRawState_setAsShot(struct FM_FilmRawState *state, uint32_t identity);
void FM_FilmRawState_select(struct FM_FilmRawState *state, uint32_t identity);
/* Keeps selected when force == 0 and keep_settings == 1; otherwise restores as_shot. */
void FM_FilmRawState_reset(struct FM_FilmRawState *state, uint32_t force,
                           uint32_t keep_settings);

/* When key selects an added film in [first_added, first_added + added_count) and
 * identity != 0, stores identity, sets *stock_key_out = 0 (PROVIA), and returns 1.
 * Otherwise clears selected, sets *stock_key_out = key, and returns 0. */
int FM_FilmRawState_apply(struct FM_FilmRawState *state, uint32_t key,
                          uint32_t first_added, uint32_t added_count,
                          uint32_t identity, uint32_t *stock_key_out);

/* Decodes tag 0x1f05 (0x1000 | key) from a little-endian MakerNote IFD when
 * FilmMode (0x1401) is 0 (PROVIA) and key lies in [first_added, first_added + added_count).
 * Returns the key or 0. */
uint32_t FM_FilmRawState_decodeMakerNote(const uint8_t *directory, uint32_t span,
                                         uint32_t first_added, uint32_t added_count);

/* Returns 1 when developing a RAW conversion still in PLAY mode returning to
 * still_return, setting *identity_out = selected for stored == 0 (PROVIA) or 0
 * for any other stored film. Otherwise returns 0. */
int FM_FilmRawState_rawStillOverride(const struct FM_FilmRawState *state,
                                     uint32_t ui_mode, uint32_t play_mode,
                                     uintptr_t caller, uintptr_t still_return,
                                     uint32_t stored, uint32_t *identity_out);

#endif

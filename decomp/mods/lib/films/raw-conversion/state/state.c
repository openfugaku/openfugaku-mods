#include "fm_film_raw_state.h"
#include "x70_makernote_short.h"

static int is_added(uint32_t key, uint32_t first_added, uint32_t added_count)
{
    return added_count != 0u && key >= first_added && (key - first_added) < added_count;
}

void FM_FilmRawState_init(struct FM_FilmRawState *state)
{
    if (!state)
        return;
    state->selected = 0u;
    state->as_shot = 0u;
}

void FM_FilmRawState_setAsShot(struct FM_FilmRawState *state, uint32_t identity)
{
    if (!state)
        return;
    state->as_shot = identity;
}

void FM_FilmRawState_select(struct FM_FilmRawState *state, uint32_t identity)
{
    if (!state)
        return;
    state->selected = identity;
}

void FM_FilmRawState_reset(struct FM_FilmRawState *state, uint32_t force,
                           uint32_t keep_settings)
{
    if (!state)
        return;
    if (!force && keep_settings == 1u)
        return;
    state->selected = state->as_shot;
}

int FM_FilmRawState_apply(struct FM_FilmRawState *state, uint32_t key,
                          uint32_t first_added, uint32_t added_count,
                          uint32_t identity, uint32_t *stock_key_out)
{
    if (is_added(key, first_added, added_count) && identity != 0u) {
        if (state)
            state->selected = identity;
        if (stock_key_out)
            *stock_key_out = 0u;
        return 1;
    }
    if (state)
        state->selected = 0u;
    if (stock_key_out)
        *stock_key_out = key;
    return 0;
}

uint32_t FM_FilmRawState_decodeMakerNote(const uint8_t *directory, uint32_t span,
                                         uint32_t first_added, uint32_t added_count)
{
    int film_mode, tagged;
    uint32_t key;
    if (!directory || span < 2u || span > 0x7fffffffu)
        return 0u;
    film_mode = x70_makernote_short_value(directory, (int)span, FM_FILM_RAW_MAKERNOTE_FILM_MODE);
    if (film_mode != 0)
        return 0u;
    tagged = x70_makernote_short_value(directory, (int)span, FM_FILM_RAW_MAKERNOTE_TAG);
    if (tagged < 0 || ((uint32_t)tagged & 0xff00u) != FM_FILM_RAW_MAKERNOTE_VERSION)
        return 0u;
    key = (uint32_t)tagged & 0xffu;
    return is_added(key, first_added, added_count) ? key : 0u;
}

int FM_FilmRawState_rawStillOverride(const struct FM_FilmRawState *state,
                                     uint32_t ui_mode, uint32_t play_mode,
                                     uintptr_t caller, uintptr_t still_return,
                                     uint32_t stored, uint32_t *identity_out)
{
    if (!state || ui_mode != play_mode || caller != still_return)
        return 0;
    if (identity_out)
        *identity_out = stored == 0u ? state->selected : 0u;
    return 1;
}

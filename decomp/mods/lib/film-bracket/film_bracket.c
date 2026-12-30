#include "fm_film_bracket.h"

void fm_film_bracket_slot_init(struct fm_film_bracket_slot *slot, uint32_t property)
{
    if (!slot)
        return;
    slot->property = property;
    __atomic_store_n(&slot->identity, FM_FILM_BRACKET_NONE, __ATOMIC_RELEASE);
}

int fm_film_bracket_is_added(uint32_t identity, const struct fm_film_bracket_range *range)
{
    if (!range)
        return 0;
    return identity >= range->first_added &&
           (identity - range->first_added) < range->added_count;
}

int fm_film_bracket_is_card(uint32_t identity, const struct fm_film_bracket_range *range)
{
    if (!range)
        return 0;
    return identity >= range->first_card &&
           (identity - range->first_card) < range->card_count;
}

int fm_film_bracket_is_valid(uint32_t identity, const struct fm_film_bracket_range *range)
{
    return fm_film_bracket_is_added(identity, range) ||
           fm_film_bracket_is_card(identity, range);
}

uint32_t fm_film_bracket_load(const struct fm_film_bracket_slot *slot)
{
    if (!slot)
        return FM_FILM_BRACKET_NONE;
    return __atomic_load_n(&slot->identity, __ATOMIC_ACQUIRE);
}

uint32_t fm_film_bracket_remembered(const struct fm_film_bracket_slot *slot,
                                    uint32_t stock_value,
                                    const struct fm_film_bracket_range *range)
{
    uint32_t identity;

    if (!slot || stock_value != FM_FILM_BRACKET_PROVIA)
        return FM_FILM_BRACKET_NONE;
    identity = fm_film_bracket_load(slot);
    return fm_film_bracket_is_valid(identity, range) ? identity : FM_FILM_BRACKET_NONE;
}

uint32_t fm_film_bracket_apply(struct fm_film_bracket_slot *slot,
                               uint32_t identity,
                               const struct fm_film_bracket_range *range,
                               int keep_on_invalid)
{
    if (!slot)
        return FM_FILM_BRACKET_NONE;
    if (!fm_film_bracket_is_valid(identity, range)) {
        if (keep_on_invalid)
            return fm_film_bracket_load(slot);
        __atomic_store_n(&slot->identity, FM_FILM_BRACKET_NONE, __ATOMIC_RELEASE);
        return FM_FILM_BRACKET_NONE;
    }
    __atomic_store_n(&slot->identity, identity, __ATOMIC_RELEASE);
    return identity;
}

void fm_film_bracket_clear(struct fm_film_bracket_slot *slot,
                           uint32_t stock_key,
                           const struct fm_film_bracket_range *range,
                           int keep_missing_card)
{
    if (!slot)
        return;
    if (stock_key == FM_FILM_BRACKET_PROVIA && keep_missing_card &&
        fm_film_bracket_is_card(fm_film_bracket_load(slot), range))
        return;
    __atomic_store_n(&slot->identity, FM_FILM_BRACKET_NONE, __ATOMIC_RELEASE);
}

uint32_t fm_film_bracket_ordinal_identity(const struct fm_film_bracket_slot *const *slots,
                                          uint32_t ordinal,
                                          const struct fm_film_bracket_range *range)
{
    if (!slots || ordinal < 1u || ordinal > FM_FILM_BRACKET_SLOTS)
        return FM_FILM_BRACKET_NONE;
    return fm_film_bracket_remembered(slots[ordinal - 1u], FM_FILM_BRACKET_PROVIA, range);
}

uint32_t fm_film_bracket_capture_identity(const struct fm_film_bracket_slot *const *slots,
                                          uint32_t drive_kind,
                                          uint32_t bracket_drive_kind,
                                          uint32_t frame_ordinal,
                                          uint32_t stored_film,
                                          const struct fm_film_bracket_range *range,
                                          int *is_bracket_frame)
{
    int bracket = (drive_kind == bracket_drive_kind);

    if (is_bracket_frame)
        *is_bracket_frame = bracket;
    if (!bracket || !slots || stored_film != FM_FILM_BRACKET_PROVIA)
        return FM_FILM_BRACKET_NONE;
    return fm_film_bracket_ordinal_identity(slots, frame_ordinal, range);
}

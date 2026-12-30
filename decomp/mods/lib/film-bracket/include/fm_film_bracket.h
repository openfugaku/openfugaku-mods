/* Pure 3-slot film simulation bracket state and capture-frame resolution.
 *
 * The caller owns storage (`struct fm_film_bracket_slot`) and passes the
 * body's stock drive code, built-in and SD card identity ranges, and current
 * stock value. */
#ifndef FM_FILM_BRACKET_H
#define FM_FILM_BRACKET_H

#include <stddef.h>
#include <stdint.h>

enum {
    FM_FILM_BRACKET_SLOTS = 3u,
    FM_FILM_BRACKET_PROVIA = 0u,
    FM_FILM_BRACKET_NONE = 0x7ffffffeu
};

struct fm_film_bracket_slot {
    uint32_t property;
    uint32_t identity;
};

_Static_assert(offsetof(struct fm_film_bracket_slot, identity) == 4u,
               "fm_film_bracket_slot.identity offset must remain 4");

struct fm_film_bracket_range {
    uint32_t first_added;
    uint32_t added_count;
    uint32_t first_card;
    uint32_t card_count;
};

void fm_film_bracket_slot_init(struct fm_film_bracket_slot *slot, uint32_t property);

int fm_film_bracket_is_added(uint32_t identity, const struct fm_film_bracket_range *range);
int fm_film_bracket_is_card(uint32_t identity, const struct fm_film_bracket_range *range);
int fm_film_bracket_is_valid(uint32_t identity, const struct fm_film_bracket_range *range);

uint32_t fm_film_bracket_load(const struct fm_film_bracket_slot *slot);

uint32_t fm_film_bracket_remembered(const struct fm_film_bracket_slot *slot,
                                    uint32_t stock_value,
                                    const struct fm_film_bracket_range *range);

uint32_t fm_film_bracket_apply(struct fm_film_bracket_slot *slot,
                               uint32_t identity,
                               const struct fm_film_bracket_range *range,
                               int keep_on_invalid);

void fm_film_bracket_clear(struct fm_film_bracket_slot *slot,
                           uint32_t stock_key,
                           const struct fm_film_bracket_range *range,
                           int keep_missing_card);

uint32_t fm_film_bracket_ordinal_identity(const struct fm_film_bracket_slot *const *slots,
                                          uint32_t ordinal,
                                          const struct fm_film_bracket_range *range);

uint32_t fm_film_bracket_capture_identity(const struct fm_film_bracket_slot *const *slots,
                                          uint32_t drive_kind,
                                          uint32_t bracket_drive_kind,
                                          uint32_t frame_ordinal,
                                          uint32_t stored_film,
                                          const struct fm_film_bracket_range *range,
                                          int *is_bracket_frame);

#endif

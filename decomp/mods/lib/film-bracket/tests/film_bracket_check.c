#include <stddef.h>
#include <stdio.h>

#include "fm_film_bracket.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

enum {
    FIRST_ADDED = 0x20u,
    ADDED_COUNT = 5u,
    FIRST_CARD = 200u,
    CARD_COUNT = 16u,
    CLASSIC_NEG = 0x20u,
    BLEACH_BYPASS = 0x21u,
    NOSTALGIC_NEG = 0x22u,
    REALA_ACE = 0x23u,
    NEUTRAL = 0x24u,
    CARD_200 = 200u,
    CARD_212 = 212u,
    CARD_215 = 215u,
    DRIVE_SINGLE = 0u,
    DRIVE_FILM_BKT = 6u,
    VELVIA = 3u,
    ETERNA = 0x12u
};

static const struct fm_film_bracket_range XT3_RANGE = { FIRST_ADDED, ADDED_COUNT, FIRST_CARD, 0u };
static const struct fm_film_bracket_range CARD_RANGE = { FIRST_ADDED, ADDED_COUNT, FIRST_CARD, CARD_COUNT };

static void init_bank(struct fm_film_bracket_slot bank[FM_FILM_BRACKET_SLOTS],
                      uint32_t first_prop,
                      const struct fm_film_bracket_slot *ptrs[FM_FILM_BRACKET_SLOTS])
{
    uint32_t i;

    for (i = 0; i < FM_FILM_BRACKET_SLOTS; ++i) {
        fm_film_bracket_slot_init(&bank[i], first_prop + i);
        ptrs[i] = &bank[i];
    }
}

static int test_init_ranges_and_null_safety(void)
{
    struct fm_film_bracket_slot bank[FM_FILM_BRACKET_SLOTS];
    const struct fm_film_bracket_slot *ptrs[FM_FILM_BRACKET_SLOTS];
    uint32_t i;

    fm_film_bracket_slot_init(NULL, 0x304u);
    fm_film_bracket_clear(NULL, FM_FILM_BRACKET_PROVIA, &CARD_RANGE, 1);
    CHECK(fm_film_bracket_load(NULL) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_apply(NULL, CLASSIC_NEG, &CARD_RANGE, 0) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_remembered(NULL, FM_FILM_BRACKET_PROVIA, &CARD_RANGE) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_ordinal_identity(NULL, 1u, &CARD_RANGE) == FM_FILM_BRACKET_NONE);
    CHECK(!fm_film_bracket_is_added(CLASSIC_NEG, NULL));
    CHECK(!fm_film_bracket_is_card(CARD_200, NULL));
    CHECK(!fm_film_bracket_is_valid(CLASSIC_NEG, NULL));

    init_bank(bank, 0x304u, ptrs);
    for (i = 0; i < FM_FILM_BRACKET_SLOTS; ++i) {
        CHECK(bank[i].property == 0x304u + i);
        CHECK(fm_film_bracket_load(&bank[i]) == FM_FILM_BRACKET_NONE);
        CHECK(fm_film_bracket_remembered(&bank[i], FM_FILM_BRACKET_PROVIA, &XT3_RANGE) == FM_FILM_BRACKET_NONE);
    }

    CHECK(!fm_film_bracket_is_added(0u, &XT3_RANGE));
    CHECK(!fm_film_bracket_is_added(FIRST_ADDED - 1u, &XT3_RANGE));
    CHECK(fm_film_bracket_is_added(FIRST_ADDED, &XT3_RANGE));
    CHECK(fm_film_bracket_is_added(NEUTRAL, &XT3_RANGE));
    CHECK(!fm_film_bracket_is_added(FIRST_ADDED + ADDED_COUNT, &XT3_RANGE));
    CHECK(!fm_film_bracket_is_added(0xffffffffu, &XT3_RANGE));

    /* Card IDs rejected when card_count == 0 (X-T3), accepted when card_count == 16 (X-T20/X-E3). */
    CHECK(!fm_film_bracket_is_card(CARD_200, &XT3_RANGE));
    CHECK(!fm_film_bracket_is_valid(CARD_200, &XT3_RANGE));
    CHECK(!fm_film_bracket_is_card(FIRST_CARD - 1u, &CARD_RANGE));
    CHECK(fm_film_bracket_is_card(CARD_200, &CARD_RANGE));
    CHECK(fm_film_bracket_is_card(CARD_212, &CARD_RANGE));
    CHECK(fm_film_bracket_is_card(CARD_215, &CARD_RANGE));
    CHECK(!fm_film_bracket_is_card(FIRST_CARD + CARD_COUNT, &CARD_RANGE));
    CHECK(fm_film_bracket_is_valid(CLASSIC_NEG, &CARD_RANGE));
    CHECK(fm_film_bracket_is_valid(CARD_212, &CARD_RANGE));
    CHECK(!fm_film_bracket_is_valid(0x99u, &CARD_RANGE));

    CHECK(fm_film_bracket_ordinal_identity(ptrs, 0u, &CARD_RANGE) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_ordinal_identity(ptrs, 4u, &CARD_RANGE) == FM_FILM_BRACKET_NONE);
    return 0;
}

static int test_apply_clear_and_dual_banks(void)
{
    struct fm_film_bracket_slot bank0[FM_FILM_BRACKET_SLOTS];
    struct fm_film_bracket_slot bank1[FM_FILM_BRACKET_SLOTS];
    const struct fm_film_bracket_slot *p0[FM_FILM_BRACKET_SLOTS];
    const struct fm_film_bracket_slot *p1[FM_FILM_BRACKET_SLOTS];

    init_bank(bank0, 0x1d9u, p0);
    init_bank(bank1, 0x1dcu, p1);

    CHECK(fm_film_bracket_apply(&bank0[0], CLASSIC_NEG, &CARD_RANGE, 0) == CLASSIC_NEG);
    CHECK(fm_film_bracket_apply(&bank0[1], BLEACH_BYPASS, &CARD_RANGE, 0) == BLEACH_BYPASS);
    CHECK(fm_film_bracket_apply(&bank0[2], CARD_212, &CARD_RANGE, 0) == CARD_212);

    CHECK(fm_film_bracket_apply(&bank1[0], REALA_ACE, &CARD_RANGE, 0) == REALA_ACE);
    CHECK(fm_film_bracket_apply(&bank1[1], CARD_200, &CARD_RANGE, 0) == CARD_200);
    CHECK(fm_film_bracket_apply(&bank1[2], NOSTALGIC_NEG, &CARD_RANGE, 0) == NOSTALGIC_NEG);

    CHECK(fm_film_bracket_remembered(&bank0[0], FM_FILM_BRACKET_PROVIA, &CARD_RANGE) == CLASSIC_NEG);
    CHECK(fm_film_bracket_remembered(&bank0[2], FM_FILM_BRACKET_PROVIA, &CARD_RANGE) == CARD_212);
    CHECK(fm_film_bracket_remembered(&bank1[0], FM_FILM_BRACKET_PROVIA, &CARD_RANGE) == REALA_ACE);
    CHECK(fm_film_bracket_remembered(&bank1[1], FM_FILM_BRACKET_PROVIA, &CARD_RANGE) == CARD_200);

    /* Non-PROVIA stock override hides the remembered identity without touching other slots/banks. */
    CHECK(fm_film_bracket_remembered(&bank0[1], VELVIA, &CARD_RANGE) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_remembered(&bank0[2], ETERNA, &CARD_RANGE) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_remembered(&bank1[0], FM_FILM_BRACKET_PROVIA, &CARD_RANGE) == REALA_ACE);

    /* keep_on_invalid == 1 leaves the previous slot identity untouched (X-E3). */
    CHECK(fm_film_bracket_apply(&bank0[2], FM_FILM_BRACKET_NONE, &CARD_RANGE, 1) == CARD_212);
    CHECK(fm_film_bracket_load(&bank0[2]) == CARD_212);

    /* keep_on_invalid == 0 clears the slot on an out-of-range key (X-T20/X-T3). */
    CHECK(fm_film_bracket_apply(&bank0[0], FIRST_ADDED + ADDED_COUNT, &CARD_RANGE, 0) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_load(&bank0[0]) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_apply(&bank0[0], NOSTALGIC_NEG, &CARD_RANGE, 0) == NOSTALGIC_NEG);

    /* keep_missing_card protects a missing card ID on PROVIA close, clears on explicit non-PROVIA/NONE. */
    fm_film_bracket_clear(&bank0[2], FM_FILM_BRACKET_PROVIA, &CARD_RANGE, 1);
    CHECK(fm_film_bracket_load(&bank0[2]) == CARD_212);
    fm_film_bracket_clear(&bank0[2], VELVIA, &CARD_RANGE, 1);
    CHECK(fm_film_bracket_load(&bank0[2]) == FM_FILM_BRACKET_NONE);

    /* Missing-card guard never keeps a built-in added film or when keep_missing_card == 0. */
    fm_film_bracket_clear(&bank0[1], FM_FILM_BRACKET_PROVIA, &CARD_RANGE, 1);
    CHECK(fm_film_bracket_load(&bank0[1]) == FM_FILM_BRACKET_NONE);
    fm_film_bracket_clear(&bank1[1], FM_FILM_BRACKET_PROVIA, &CARD_RANGE, 0);
    CHECK(fm_film_bracket_load(&bank1[1]) == FM_FILM_BRACKET_NONE);
    fm_film_bracket_clear(&bank1[1], FM_FILM_BRACKET_NONE, &CARD_RANGE, 1);
    CHECK(fm_film_bracket_load(&bank1[1]) == FM_FILM_BRACKET_NONE);

    /* Bank 1 slot 0 and slot 2 remain untouched. */
    CHECK(fm_film_bracket_ordinal_identity(p1, 1u, &CARD_RANGE) == REALA_ACE);
    CHECK(fm_film_bracket_ordinal_identity(p1, 2u, &CARD_RANGE) == FM_FILM_BRACKET_NONE);
    CHECK(fm_film_bracket_ordinal_identity(p1, 3u, &CARD_RANGE) == NOSTALGIC_NEG);
    return 0;
}

static int test_capture_resolution_and_fallbacks(void)
{
    struct fm_film_bracket_slot bank[FM_FILM_BRACKET_SLOTS];
    const struct fm_film_bracket_slot *ptrs[FM_FILM_BRACKET_SLOTS];
    int is_bracket = -1;

    init_bank(bank, 0x304u, ptrs);
    fm_film_bracket_apply(&bank[0], BLEACH_BYPASS, &XT3_RANGE, 0);
    /* Slot 2 stays stock PROVIA (NONE). */
    fm_film_bracket_apply(&bank[2], REALA_ACE, &XT3_RANGE, 0);

    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_SINGLE, DRIVE_FILM_BKT, 1u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 0);

    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 1u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == BLEACH_BYPASS);
    CHECK(is_bracket == 1);

    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 2u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 1);

    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 3u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == REALA_ACE);
    CHECK(is_bracket == 1);

    /* Non-PROVIA stored film always falls back to stock. */
    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 1u,
                                           VELVIA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 1);
    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 3u,
                                           ETERNA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 1);

    /* Invalid ordinals (0, 4) fall back to stock. */
    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 0u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 1);
    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 4u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 1);

    /* NULL slots or NULL is_bracket_frame handled safely. */
    CHECK(fm_film_bracket_capture_identity(NULL, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 1u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 1);
    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 1u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           NULL) == BLEACH_BYPASS);

    /* Corrupted identity outside range falls back to NONE. */
    bank[0].identity = CARD_200;
    CHECK(fm_film_bracket_capture_identity(ptrs, DRIVE_FILM_BKT, DRIVE_FILM_BKT, 1u,
                                           FM_FILM_BRACKET_PROVIA, &XT3_RANGE,
                                           &is_bracket) == FM_FILM_BRACKET_NONE);
    CHECK(is_bracket == 1);
    return 0;
}

int main(void)
{
    if (test_init_ranges_and_null_safety() || test_apply_clear_and_dual_banks() ||
        test_capture_resolution_and_fallbacks())
        return 1;
    puts("ok");
    return 0;
}

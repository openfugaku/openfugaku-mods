/* The final behavior of GRAIN EFFECT on EXR II, compiled from the header grain.c grains with: every STRENGTH and SIZE
 * at every ISO class, for ACROS and for the other films. */
#include <assert.h>
#include <string.h>
#include "../grain_exr2.h"

#define CLASSES 10
enum { SMALL = X70_GRAIN_SIZE_SMALL, LARGE = X70_GRAIN_SIZE_MEDIUM, NR_0 = 2, NR_PLUS_1 = 3 };

/* Engine strengths (Q4 luma sd) by ISO class, whole stops from ISO 100, worked out by hand from the X100VI's levels
 * (WEAK 8, STRONG 16) and the measured units. */
static const unsigned int manual[2][SIZE_COUNT][CLASSES] = {
    {{138, 138, 138, 138, 128, 115, 97, 97, 97, 97}, {58, 58, 58, 58, 54, 49, 41, 41, 41, 41}},
    {{276, 276, 276, 276, 256, 230, 193, 193, 193, 193}, {116, 116, 116, 116, 108, 97, 81, 81, 81, 81}},
};
/* AUTO: 0, 0.5, 0.625, 1 and 1.25 times WEAK's level at the menu's SIZE. */
static const unsigned int automatic[SIZE_COUNT][CLASSES] = {
    {0, 0, 0, 69, 80, 115, 121, 121, 121, 121}, {0, 0, 0, 29, 34, 49, 51, 51, 51, 51},
};
static const unsigned int auto_roughness[CLASSES] = {0, 0, 0, 16, 20, 32, 40, 40, 40, 40};
/* ACROS at NOISE REDUCTION 0: its own grain, alone and added to WEAK and STRONG SMALL. */
static const unsigned int acros_own[CLASSES] = {37, 37, 37, 37, 67, 62, 47, 53, 84, 168};
static const unsigned int acros_small_sum[2][CLASSES] = {
    {183, 183, 183, 183, 200, 185, 141, 137, 168, 252},
    {294, 290, 288, 286, 298, 278, 221, 219, 251, 334},
};

static void check(int graininess, int size, unsigned int acros, unsigned int iso, unsigned int noise_reduction,
                  unsigned int strength, unsigned int engine_size, unsigned int pair)
{
    struct FM_GrainExr2Look look;
    int on = FM_GrainExr2_look(graininess, size, acros, iso, noise_reduction, &look);
    assert(on == (strength != 0));
    if (!on)
        return;
    assert(look.strength == strength);
    assert(look.size == engine_size);
    assert(look.pair == pair);
    assert(look.soft == (graininess != GRAININESS_STRONG));
}

static void other_films(unsigned int iso)
{
    for (int size = 0; size < SIZE_COUNT; ++size) {
        check(GRAININESS_OFF, size, 0, iso, NR_0, 0, 0, 0);
        for (int graininess = GRAININESS_WEAK; graininess <= GRAININESS_STRONG; ++graininess)
            check(graininess, size, 0, iso, NR_0, manual[graininess - 1][size][iso], size ? LARGE : SMALL, 0);
    }
}

static void acros(unsigned int iso)
{
    for (int size = 0; size < SIZE_COUNT; ++size) {
        /* OFF and AUTO leave ACROS its own fine grain, whatever the SIZE. */
        check(GRAININESS_OFF, size, 1, iso, NR_0, acros_own[iso], SMALL, 0);
        check(GRAININESS_AUTO, size, 1, iso, NR_0, acros_own[iso], SMALL, 0);
    }
    for (int graininess = GRAININESS_WEAK; graininess <= GRAININESS_STRONG; ++graininess) {
        check(graininess, SIZE_SMALL, 1, iso, NR_0, acros_small_sum[graininess - 1][iso], SMALL, 0);
        /* LARGE is the other films' LARGE, with ACROS's own fine grain beside it, not added into it. */
        check(graininess, SIZE_LARGE, 1, iso, NR_0, manual[graininess - 1][SIZE_LARGE][iso], LARGE, acros_own[iso]);
        /* NOISE REDUCTION +1 takes ACROS's grain and SMALL grain away, and leaves LARGE. */
        check(graininess, SIZE_SMALL, 1, iso, NR_PLUS_1, 0, 0, 0);
        check(graininess, SIZE_LARGE, 1, iso, NR_PLUS_1, manual[graininess - 1][SIZE_LARGE][iso], LARGE, 0);
    }
}

/* AUTO is a strength only: a grained AUTO shot has the menu's SIZE, at the strength that SIZE's units give. */
static void auto_keeps_the_size(unsigned int iso)
{
    struct FM_GrainExr2Look small, large;
    int on = FM_GrainExr2_look(GRAININESS_AUTO, SIZE_SMALL, 0, iso, NR_0, &small);
    check(GRAININESS_AUTO, SIZE_SMALL, 0, iso, NR_0, automatic[SIZE_SMALL][iso], SMALL, 0);
    check(GRAININESS_AUTO, SIZE_LARGE, 0, iso, NR_0, automatic[SIZE_LARGE][iso], LARGE, 0);
    assert(FM_GrainExr2_look(GRAININESS_AUTO, SIZE_LARGE, 0, iso, NR_0, &large) == on);
    if (!on)
        return;
    assert(small.size == SMALL && large.size == LARGE);
    assert(!small.pair && !large.pair);
    assert(small.strength > large.strength && large.strength);
}

/* The next still's store and JPEG space, decided from the last still: any STRENGTH but OFF expects grain whatever that
 * still was, with the look it had when it had one. OFF expects only ACROS's own grain, after an ACROS still. */
static void expected(unsigned int iso)
{
    for (int graininess = GRAININESS_OFF; graininess < GRAININESS_COUNT; ++graininess)
        for (int size = 0; size < SIZE_COUNT; ++size)
            for (unsigned int film = 0; film < 2; ++film)
                for (unsigned int noise_reduction = 0; noise_reduction < 5; ++noise_reduction) {
                    struct FM_GrainExr2Look last, next;
                    int had = FM_GrainExr2_look(graininess, size, film, iso, noise_reduction, &last);
                    int on = FM_GrainExr2_expected(graininess, size, film, iso, noise_reduction, &next);
                    assert(on == (graininess != GRAININESS_OFF || had));
                    if (!on)
                        continue;
                    assert(next.strength);
                    if (had)
                        assert(!memcmp(&next, &last, sizeof next));
                    else
                        assert(next.size == (size ? LARGE : SMALL) && !next.pair);
                }
}

int main(void)
{
    static const unsigned char levels[GRAININESS_COUNT] = {0, 8, 16, 0};
    static const unsigned char auto_levels[CLASSES] = {0, 0, 0, 4, 5, 8, 10, 10, 10, 10};
    assert(!memcmp(graininess_strength, levels, sizeof levels));
    assert(sizeof grain_auto_level == sizeof auto_levels && !memcmp(grain_auto_level, auto_levels, sizeof auto_levels));
    for (unsigned int iso = 0; iso < CLASSES; ++iso) {
        other_films(iso);
        acros(iso);
        auto_keeps_the_size(iso);
        expected(iso);
        for (unsigned int film = 0; film < 2; ++film) {
            assert(FM_GrainExr2_roughness(GRAININESS_OFF, film, iso) == 0);
            assert(FM_GrainExr2_roughness(GRAININESS_WEAK, film, iso) == 32);
            assert(FM_GrainExr2_roughness(GRAININESS_STRONG, film, iso) == 64);
        }
        assert(FM_GrainExr2_roughness(GRAININESS_AUTO, 0, iso) == auto_roughness[iso]);
        assert(FM_GrainExr2_roughness(GRAININESS_AUTO, 1, iso) == 0);
    }
    /* Out of range: no grain, SMALL, the last ISO class, NOISE REDUCTION 0. */
    check(-1, 0, 0, 1, NR_0, 0, 0, 0);
    check(GRAININESS_COUNT, 0, 0, 1, NR_0, 0, 0, 0);
    check(GRAININESS_WEAK, SIZE_COUNT, 0, 1, NR_0, manual[0][SIZE_SMALL][1], SMALL, 0);
    check(GRAININESS_WEAK, SIZE_SMALL, 0, 40, NR_0, manual[0][SIZE_SMALL][9], SMALL, 0);
    check(GRAININESS_OFF, SIZE_SMALL, 1, 1, 5, acros_own[1], SMALL, 0);
    return 0;
}

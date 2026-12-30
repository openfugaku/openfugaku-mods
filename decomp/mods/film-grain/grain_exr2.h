#ifndef FM_GRAIN_EXR2_H
#define FM_GRAIN_EXR2_H

/* GRAIN EFFECT on EXR II: the engine strength, size and ACROS share of a shot, from the settings and the still's
 * film, ISO class and NOISE REDUCTION. Pure: grain.c and the host tests compile the same code. */
#include "x70_grain.h"
#include "grain_auto.h"

enum { GRAININESS_OFF, GRAININESS_WEAK, GRAININESS_STRONG, GRAININESS_AUTO, GRAININESS_COUNT };
enum { SIZE_SMALL, SIZE_LARGE, SIZE_COUNT };

struct FM_GrainExr2Look {
    unsigned int strength;  /* x70_grain_run.strength, .size, .soft and .pair */
    unsigned int size, soft, pair;
};

static const unsigned int size_table[SIZE_COUNT] = {X70_GRAIN_SIZE_SMALL, X70_GRAIN_SIZE_MEDIUM};

/* ACROS's built-in grain. The X100VI sums its SMALL grain pair from an ISO term, an NR
 * term and GRAIN EFFECT's SMALL strength, in levels where WEAK and STRONG are
 * 8 and 16; ACROS (class 2) has these ISO and NR terms, other films none.
 * LARGE grain is a separate pair that the terms leave alone.
 * The ISO term is indexed by this body's ISO class: floor((sensitivity - 500) / 100), whole stops from class 0
 * at ISO 100, thirds rounding down (noise-reduction's stage_lines.c). The X100VI's step k is ISO 100 * 2^(k - 1),
 * step 1 covering ISO 100-160, so class c is step c + 1 of
 * its ramp 2 x5, 4 x3, 5, 8, 16 x5. The NR term is
 * indexed by NOISE REDUCTION -2..+2, read as the X100VI's levels of the same
 * name; +1 and above force the pair, user SMALL grain included, to zero. */
static const unsigned char acros_iso_level[10] = {2, 2, 2, 2, 4, 4, 4, 5, 8, 16};
static const signed char acros_nr_level[5] = {2, 1, 0, -128, -128};

/* The X100VI's levels: GRAININESS (WEAK 8, STRONG 16) and ACROS's SMALL pair level per GRAININESS. Its
 * builder only sums levels; its saved JPEGs measure 0.953 8-bit luma codes of sd per level per pixel, flat
 * over luma to Y 192 (lib/grain's level amplitudes carry the fall above it), and the tables do not scale with
 * resolution. LARGE grain is the engine's
 * middle size: the X100VI's measures 0.455 of SMALL's sd on the probe's flat grays; the LARGE template (seed 150) through this body's
 * JPEG keeps 0.90 of SMALL's sd per unit of strength, so 128 / 256 of it. */
static const unsigned char graininess_strength[GRAININESS_COUNT] = {0, 8, 16, 0};
static const unsigned char acros_small[GRAININESS_COUNT] = {0, 8, 16, 0};
#define LARGE_Q8 128u
/* SMALL through this body's JPEG: the camera's SMALL (DSCF1726-1729, 2026-11-23) measured 0.92 of the host's sd with
 * lags 0.23 / -0.08 along rows, a mild low-pass the shaped identity kernel cannot carry. SMALL's {128, -13, 6}
 * kernel (lib/grain) leaves lags 0.07 / -0.04 after it, keeping 0.95 of the identity's sd; SMALL_Q8 brings WEAK and
 * STRONG into the X100VI's 7.35-7.75 and 15.05-15.94 codes (tools/film_grain/small_refit.py). ACROS's SMALL units
 * were fitted on the identity kernel: ACROS_SMALL_Q8 keeps their sd. */
#define SMALL_Q8 304u
#define ACROS_SMALL_Q8 271u
/* Output sd per level, Q8, by ISO class (whole stops, class 0 ISO 100), interpolated in log ISO between the
 * measured points. Other films: 0.91 to ISO 800, 0.84 at 2500, 0.64 from 6400: the X100VI's 0.953 code per level
 * (measured at ISO 250) over the 1.047 codes per unit this body's camera JPEGs
 * measure, with the higher classes kept in proportion. ACROS, fitted on its OFF, NR and
 * WEAK jobs at the exact ISO terms: 1.08 to ISO 800, 0.99 at 2500, 0.70 at
 * 6400, 0.62 from 12800. ACROS STRONG reads below the level sum, less at high ISO: a residual factor per class,
 * fitted on the STRONG jobs (0.87 at ISO 800, 0.89 at 125 and 2500, 0.95 at 6400, 1.0 at 12800). */
static const unsigned short iso_unit_q8[10] = {233, 233, 233, 233, 216, 194, 163, 163, 163, 163};
static const unsigned short acros_unit_q8[10] = {276, 276, 276, 276, 253, 233, 178, 159, 159, 159};
static const unsigned char acros_strong_q8[10] = {229, 227, 225, 223, 229, 232, 242, 255, 255, 255};

/* AUTO (grain_auto.h): grain_auto_level's X100VI level in place of WEAK's 8, at the menu's SIZE, through the same ISO
 * units, so a fixed multiple of WEAK at the same size and ISO. ACROS keeps its own grain, as with OFF. */

/* A grain level sum at unit_q8 (Q8 sd per level) as an engine strength (Q4 sd), 0 below 0. */
static unsigned int level_strength(int level, unsigned int unit_q8)
{
    return level <= 0 ? 0u : ((unsigned int)level * unit_q8 + 8u) / 16u;
}

/* 0 for no grain. ACROS's own pair adds to SMALL grain, stands alone with GRAIN EFFECT OFF or AUTO, and stays beside
 * LARGE grain. */
static inline int FM_GrainExr2_look(int graininess, int size, unsigned int acros, unsigned int iso_class,
                                    unsigned int noise_reduction, struct FM_GrainExr2Look *look)
{
    unsigned int strength, grain_size, beside = 0;
    if (graininess < 0 || graininess >= GRAININESS_COUNT)
        return 0;
    if (size < 0 || size >= SIZE_COUNT)
        size = 0;
    if (iso_class > 9)
        iso_class = 9;
    strength = level_strength(graininess == GRAININESS_AUTO && !acros ? grain_auto_level[iso_class]
                                                                      : graininess_strength[graininess],
                              iso_unit_q8[iso_class] * (size ? LARGE_Q8 : SMALL_Q8) / 256u);
    grain_size = size_table[size];
    if (acros) {
        int pair = acros_iso_level[iso_class] + acros_nr_level[noise_reduction < 5 ? noise_reduction : 2];
        unsigned int unit = acros_unit_q8[iso_class] * ACROS_SMALL_Q8 / 256u;
        if (!strength || !size) {
            strength = level_strength(pair + acros_small[graininess],
                                      graininess == GRAININESS_STRONG ? unit * acros_strong_q8[iso_class] / 256u : unit);
            grain_size = X70_GRAIN_SIZE_SMALL;
        } else {
            beside = level_strength(pair, unit);
        }
    }
    look->strength = strength;
    look->size = grain_size;
    look->soft = graininess != GRAININESS_STRONG;
    look->pair = beside;
    return strength != 0;
}

/* What the next still may need, before its film, ISO and NOISE REDUCTION are known: the last still's look, or the
 * lightest one of the settings where that still got none (AUTO below ISO 800, ACROS SMALL at NOISE REDUCTION +1). 0
 * only with GRAIN EFFECT OFF after a still without ACROS's own grain. The store and the JPEG's output space both
 * follow this. */
static inline int FM_GrainExr2_expected(int graininess, int size, unsigned int acros, unsigned int iso_class,
                                        unsigned int noise_reduction, struct FM_GrainExr2Look *look)
{
    int on = FM_GrainExr2_look(graininess, size, acros, iso_class, noise_reduction, look);
    for (iso_class = 0; !on && iso_class < sizeof grain_auto_level; ++iso_class)
        on = FM_GrainExr2_look(graininess, size, 0, iso_class, noise_reduction, look);
    return on;
}

/* A shot's GrainEffectRoughness: the X100VI's 32 WEAK and 64 STRONG; AUTO writes its level times 4, 32 per WEAK. 0
 * when GRAIN EFFECT adds none, ACROS's own grain included. */
static inline unsigned int FM_GrainExr2_roughness(int graininess, unsigned int acros, unsigned int iso_class)
{
    if (graininess == GRAININESS_AUTO)
        return acros ? 0u : grain_auto_level[iso_class > 9 ? 9 : iso_class] * 4u;
    return graininess > 0 && graininess < GRAININESS_AUTO ? (unsigned int)graininess * 32u : 0u;
}

#endif

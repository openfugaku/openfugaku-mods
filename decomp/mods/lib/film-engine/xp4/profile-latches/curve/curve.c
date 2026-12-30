/* lib/films/xt4 curve stage: an added film's tone curves, on the bodies whose film_curve_select is
 * bound (lib.json: xp4.target_sources; the X-S10 3.11, 0x021399cc).
 *
 * film_curve_select(profile, out) is the X-Processor 4 routine lib/films/picker/xpro3-200-xp4 hooks on the
 * X-E4 2.01 and X-Pro3 2.00, and lib/films/xt3 on the X-T3 5.11. Stock picks five halfwords at
 * out + 0xda..0xe2, then fills the curves: three channel31 records (one per channel) at out,
 * out + 0x3e and out + 0x7c, and the second record's 10-byte segment header at out + 0xba. On
 * stock's film path (profile +0x59 set) the records are the film's; with the film flag clear,
 * stock broadcasts one film-independent record to the three channels, which stays stock.
 *
 * The hook runs stock first, then writes the recipe's knots to the three channels (a recipe
 * without a curve per channel gives its one curve to each), when the slot computation latched an
 * added film for this profile (gate.c: the recipe's slot, alternate mode 0, curves not kept) and stock's header
 * is a stock film's: 3,3,4,5,6,6,6,7,6,6, which the recipes' knots are on and PROVIA and every stock color film but
 * one use, or CLASSIC Neg.'s 1,1,2,3,4,5,6,7,7,7, which a card film based on
 * CLASSIC Neg. meets on that film's slot. There the hook writes the recipes' header with the knots, as stock's
 * callers copy the header from out + 0xba with the curves. A build with another header keeps stock's curves.
 *
 * Nothing here writes stored state. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/film_xt4.h"
#include "fm_film_recipe.h"

enum {
    PROFILE_FILM_FLAG = 0x59,       /* 0: stock's film-independent curve */
    CURVE_STRIDE = 0x3e,
    CURVE_HEADER = 0xba,
    SEGMENTS = 10
};
static const unsigned char standard_segments[SEGMENTS] = { 3, 3, 4, 5, 6, 6, 6, 7, 6, 6 };
static const unsigned char classic_neg_segments[SEGMENTS] = { 1, 1, 2, 3, 4, 5, 6, 7, 7, 7 };

static int header_is(const unsigned char *header, const unsigned char *segments)
{
    unsigned int i;

    for (i = 0; i < SEGMENTS; i++)
        if (header[i] != segments[i])
            return 0;
    return 1;
}

/* Diagnostics, read by the tests and the guides: builds whose curves the recipe replaced (and
 * processing.c's count of every substitution). */
volatile unsigned int film_sims_curve_applied;
extern volatile unsigned int film_sims_applied;

typedef unsigned int stock2(unsigned int, unsigned int);
void film_curve_hook_stock(void);
int film_curve_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *out = (unsigned char *)args[1];
    const struct xt4_film_recipe *recipe;
    unsigned int i;

    args[0] = FM_ENTRY_ARGS_STOCK(film_curve_hook, stock2)(args[0], args[1]);
    recipe = film_xt4_replacing(profile, XT4_KEEP_CURVE);
    if (!recipe || !profile[PROFILE_FILM_FLAG])
        return 1;
    if (!header_is(out + CURVE_HEADER, standard_segments)) {
        if (!header_is(out + CURVE_HEADER, classic_neg_segments))
            return 1;
        for (i = 0; i < SEGMENTS; i++)
            out[CURVE_HEADER + i] = standard_segments[i];
    }
    FM_film_tone_knots((unsigned short *)out, recipe->points, XT4_TONE_KNOTS);
    FM_film_tone_knots((unsigned short *)(out + CURVE_STRIDE), recipe->channels ? recipe->points2 : recipe->points,
                       XT4_TONE_KNOTS);
    FM_film_tone_knots((unsigned short *)(out + 2 * CURVE_STRIDE), recipe->channels ? recipe->points3 : recipe->points,
                       XT4_TONE_KNOTS);
    film_sims_curve_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_curve_select, film_curve_hook);

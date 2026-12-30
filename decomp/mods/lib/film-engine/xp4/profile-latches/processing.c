/* lib/films/xt4 processing: added films on the X-T4 2.12, the X-S10 3.11 and the
 * X-E4 2.01, ported from lib/films/xt3. The X-E4's routines are the X-T4's with some profile fields
 * four bytes lower (include/film_profile_offsets.h); offsets named below are the X-T4's.
 *
 * The added films are keys of the FILM SIMULATION choice over PROVIA (lib/films' xpp/choice.c):
 * the stored film stays PROVIA and nothing is spent in a stored value. Stock maps a build's
 * stored film to a slot (film_slot_for_stored); the hook asks the look source,
 * which answers a look only for stored value 0 (PROVIA) while an
 * added film is selected, has stock compute the slot of the recipe's base, and latches the answer
 * for the build's profile (gate.c, latch.c: live view and the still build different profiles, on
 * different cores). The added films' base is PROVIA (slot 0); a recipe on another base runs on
 * that film's slot. The later stages of that profile's build replace stock's data with the
 * recipe's, except the groups the recipe keeps (XT4_KEEP_*):
 *
 *   film_matrix_row_read   RGB matrix (9 x Q10), with stock's identity-row and scale adjustments
 *   film_curve_select      the three 31-knot tone curves (out + 0, 0x3e, 0x7c; curve.c)
 *
 * The profile offsets are the X-T3's where the X-T4's aligned instructions read the same field,
 * and the slot byte moves from +0x58 to +0x5a (test_body_constants.py derives each one from the
 * two bodies' code). Only a profile whose slot byte is the recipe's and whose alternate-mode
 * byte (+0x13a) is 0 takes the recipe (gate.c): the alternate modes (1, 2) read other store
 * bytes and bypass the film tables. The X-T4 adds one case the X-T3 lacks: profile +0x148 == 7 makes stock emit the
 * identity matrix, which stays stock.
 *
 * The tone curves are curve.c's, on the bodies whose film_curve_select is bound (lib.json's
 * xp4.target_sources: the X-S10 3.11, 0x021399cc). That routine is the X-E4's and X-Pro3's
 * film_curve_select (lib/films/picker/xpro3-200-xp4 hooks it): it writes the three channel31 curves of
 * the profile at out, +0x3e and +0x7c. The XP4 sibling locator refuses the name against the
 * X-T3 (best masked similarity 0.426), whose routine inlines the curve fill, so the X-S10's is a
 * reviewed pin (tools/bringup/locators/reviewed_address.py). The X-T4's twin is 0x208ce34; until
 * it is bound there, an added film keeps PROVIA's tone curves on the X-T4.
 *
 * The chroma row and the luma bands are chroma.c's, on the bodies whose builders are reviewed
 * (lib.json's xp4.target_sources: the X-S10 3.11; test_xs10_body.py checks the profile fields,
 * the base read's order and the band layout against chroma.c's constants). The sibling locator
 * publishes film_chroma_base_read at masked similarity 0.382 and film_luma_band_build at 0.757,
 * so the X-T4's routines (0x2086104, 0x2086720) wait for the same review, and an added film
 * keeps PROVIA's chroma and luma bands there.
 *
 * Not hooked: film_highlight_family_get, refused by the locator (masked similarity 0.260); the
 * generated recipes name no family.
 *
 * Nothing here writes stored state. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/fm_film_xp4_private.h"
#include "target/fm_film_look.h"
#include "fm_film_recipe.h"
#include "include/film_profile_offsets.h"

enum {
    IDENTITY_MATRIX_MODE = 7        /* PROFILE_IDENTITY_MATRIX: stock emits the identity matrix */
};

/* Diagnostics, read by the tests (gate.c has film_sims_active and film_sims_slot_refused). */
volatile unsigned int film_sims_slot_calls;
volatile unsigned int film_sims_applied;      /* builds that substituted data */

/* film_slot_for_stored(slot_out, stored): stock computes the slot of the selector's recipe's
 * base (the stored value itself without a recipe), then the answer is latched for the profile
 * (gate.c). The recipe is the open RAW CONVERSION's for the build that returns to it (args[-1] is the
 * caller), else live view's. Its callers pass profile + 0x5a as slot_out, and stock writes the slot there for
 * every stored value. A stored film other than PROVIA (stored 2 shares slot 0 with it, as on
 * the X-T3: lib/films/xt3/README.md) clears the profile's latch, as the selector answers 0 for
 * it. The built-in recipes' base is PROVIA (0), the stored value they are chosen on, so stock
 * computes what it would without them. */
typedef unsigned int stock2(unsigned int, unsigned int);
void film_slot_hook_stock(void);
int film_slot_hook(unsigned int *args)
{
    unsigned char *slot_out = (unsigned char *)args[0];
    FM_FilmId film;
    const FM_FilmLook *look = FM_FilmXp4_profileLook(args[1], args[-1], &film);

    film_sims_slot_calls++;
    if (look)
        args[1] = look->recipe.base;
    args[0] = FM_ENTRY_ARGS_STOCK(film_slot_hook, stock2)(args[0], args[1]);
    film_xt4_slot_latch(slot_out, look ? &look->recipe : 0, look ? look->active : 0);
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_slot_for_stored, film_slot_hook);

/* film_matrix_row_read(out, profile): stock first (it picks the row and reads it), then the
 * recipe's coefficients through the same two adjustments stock makes after reading a row:
 * profile +0x4a == 0x18 makes the first row identity, and +0x73 == 7 with +0x97 set scales
 * every coefficient by a percentage of the step at +0x96 (lib/film-recipe). out is
 * {u8 1, 9 x s16}. With +0x148 == 7 stock writes the identity matrix instead of the row, and
 * the recipe does not replace it. */
void film_matrix_hook_stock(void);
int film_matrix_hook(unsigned int *args)
{
    unsigned char *out = (unsigned char *)args[0];
    const unsigned char *profile = (const unsigned char *)args[1];
    const struct xt4_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_matrix_hook, stock2)(args[0], args[1]);
    recipe = film_xt4_replacing(profile, XT4_KEEP_MATRIX);
    if (!recipe || profile[PROFILE_IDENTITY_MATRIX] == IDENTITY_MATRIX_MODE)
        return 1;
    FM_film_matrix_substitute((short *)(out + 2), recipe->matrix, profile[PROFILE_IDENTITY_ROW] == 0x18,
                              FM_film_matrix_scale_percent(profile[PROFILE_SCALE_MODE], profile[PROFILE_SCALE_ON],
                                                           profile[PROFILE_SCALE_STEP], profile[PROFILE_SCALE_OWN]));
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_matrix_row_read, film_matrix_hook);

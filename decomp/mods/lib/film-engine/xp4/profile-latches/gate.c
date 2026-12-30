/* lib/films/xt4 gate: which recipe the stages of a build take, and what a slot computation latches.
 *
 * A recipe runs on a stock slot, its base's (film_xt4.h: base, the stored film value stock computes the slot of;
 * slot, the answer). The built-in films are PROVIA's (base 0, slot 0); a card film runs on its base film's slot, so
 * every stage it does not replace is stock's for that film. The slot computation (processing.c) has stock compute the
 * slot of the recipe's base and latches the recipe for the build's profile only when stock answers the recipe's slot:
 * a recipe whose slot disagrees with stock latches nothing (film_sims_slot_refused), so its build stays stock.
 *
 * A stage takes the latched recipe while the profile is on the recipe's slot and in alternate mode 0 (+0x13a; modes 1
 * and 2 read other store bytes and bypass the film tables), and leaves to stock each group the recipe keeps
 * (XT4_KEEP_*). The chroma and luma stages also follow stock's film_image_diff: with neither film flag (+0x59,
 * +0x4b) set and a slot outside 2..3 and 0xc..0xf, stock reads one film-independent cfg row, which stays stock.
 *
 * No hooks here: tests/test_gate.py runs this file on the host with latch.c. Nothing here writes stored state. */
#include "include/film_xt4.h"
#include "include/film_profile_offsets.h"

enum {
    PROFILE_FILM_FLAG = 0x59,       /* film_image_diff's first argument */
    PROFILE_FILM_FLAG2 = 0x4b,      /* its second */
    KEYED_SLOTS_LOW = 2,            /* film_image_diff: slots 2..3 ... */
    KEYED_SLOTS_LOW_COUNT = 2,
    KEYED_SLOTS_HIGH = 0xc,         /* ... and 0xc..0xf are film-keyed without a flag */
    KEYED_SLOTS_HIGH_COUNT = 4
};

/* Diagnostics, read by the tests and the guides. film_sims_active: 0, no recipe; else the look's own
 * number (FM_FilmLook.active). Set by every slot computation. */
volatile unsigned int film_sims_active;
volatile unsigned int film_sims_slot_refused;

/* Each build profile's latch (latch.c). */
static struct film_xt4_latches profiles;

const struct xt4_film_recipe *film_xt4_slot_latch(unsigned char *slot_out, const struct xt4_film_recipe *recipe,
                                                  unsigned int active)
{
    if (recipe && *slot_out != recipe->slot) {
        film_sims_slot_refused++;
        recipe = 0;
    }
    film_xt4_latch_set(&profiles, slot_out - PROFILE_SLOT, recipe);
    film_sims_active = recipe ? active : 0;
    return recipe;
}

const struct xt4_film_recipe *film_xt4_recipe_for(const unsigned char *profile)
{
    const struct xt4_film_recipe *recipe = film_xt4_latch_get(&profiles, profile);

    return recipe && profile[PROFILE_SLOT] == recipe->slot && profile[PROFILE_SPECIAL] == 0 ? recipe : 0;
}

const struct xt4_film_recipe *film_xt4_replacing(const unsigned char *profile, unsigned int keep)
{
    const struct xt4_film_recipe *recipe = film_xt4_recipe_for(profile);

    return recipe && !(recipe->keep & keep) ? recipe : 0;
}

int film_xt4_film_keyed(const unsigned char *profile)
{
    unsigned int slot = profile[PROFILE_SLOT];

    return profile[PROFILE_FILM_FLAG] || profile[PROFILE_FILM_FLAG2] ||
           slot - KEYED_SLOTS_LOW < KEYED_SLOTS_LOW_COUNT || slot - KEYED_SLOTS_HIGH < KEYED_SLOTS_HIGH_COUNT;
}

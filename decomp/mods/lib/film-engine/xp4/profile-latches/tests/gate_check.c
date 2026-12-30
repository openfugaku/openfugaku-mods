/* Host check of lib/films/xt4 gate.c with the generated recipes: the built-ins run on PROVIA's slot and keep nothing,
 * a recipe on another base takes its stages only on its slot and leaves kept groups stock, and film_sims_active
 * stays in range for a recipe that is not a built-in. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "film_xt4.h"

enum { SLOT = 0x5a, SPECIAL = 0x13a, FLAG = 0x59, FLAG2 = 0x4b, ACTIVE_OTHER = 0xff };

extern volatile unsigned int film_sims_active, film_sims_slot_refused;

static unsigned char profiles[2][0x200];

static void check(int ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "gate: %s\n", what);
        exit(1);
    }
}

/* What stock's film_slot_for_stored leaves: the slot byte written, then the hook latches. */
static const struct xt4_film_recipe *slot_computation(unsigned char *profile, unsigned int stock_slot,
                                                      const struct xt4_film_recipe *recipe)
{
    unsigned int active = recipe >= xt4_film_recipes && recipe < xt4_film_recipes + XT4_FILM_COUNT ?
        (unsigned int)(recipe - xt4_film_recipes) + 1 : ACTIVE_OTHER;
    profile[SLOT] = (unsigned char)stock_slot;
    return film_xt4_slot_latch(profile + SLOT, recipe, active);
}

static void built_ins(void)
{
    unsigned char *profile = profiles[0];
    unsigned int i, keep;

    for (i = 0; i < XT4_FILM_COUNT; i++) {
        const struct xt4_film_recipe *recipe = &xt4_film_recipes[i];

        check(recipe->keep == 0 && recipe->base == 0 && recipe->slot == 0, "a built-in is PROVIA's and keeps nothing");
        check(slot_computation(profile, 0, recipe) == recipe, "a built-in latches on PROVIA's slot");
        check(film_sims_active == i + 1, "film_sims_active is 1 + a built-in's index");
        check(film_xt4_recipe_for(profile) == recipe, "a built-in's build takes it");
        for (keep = XT4_KEEP_MATRIX; keep <= XT4_KEEP_LUMA; keep <<= 1)
            check(film_xt4_replacing(profile, keep) == recipe, "a built-in replaces every group");
        profile[SPECIAL] = 1;
        check(!film_xt4_recipe_for(profile), "an alternate mode stays stock");
        profile[SPECIAL] = 0;
        profile[SLOT] = 2;
        check(!film_xt4_recipe_for(profile), "another slot stays stock");
    }
    check(!slot_computation(profile, 0, 0) && film_sims_active == 0, "no recipe clears the latch");
    check(!film_xt4_recipe_for(profile), "a cleared profile takes nothing");
}

static void other_base(void)
{
    static struct xt4_film_recipe card;
    unsigned char *live = profiles[0], *still = profiles[1];
    unsigned int refused = film_sims_slot_refused;

    memcpy(&card, &xt4_film_recipes[0], sizeof card);
    card.base = 9;
    card.slot = 2;
    card.keep = XT4_KEEP_MATRIX | XT4_KEEP_LUMA;

    check(slot_computation(still, 2, &card) == &card, "a recipe latches when stock answers its slot");
    check(film_sims_active == ACTIVE_OTHER, "film_sims_active of a recipe that is not a built-in");
    check(film_xt4_recipe_for(still) == &card, "its build takes it on its slot");
    check(!film_xt4_replacing(still, XT4_KEEP_MATRIX), "a kept matrix stays stock");
    check(!film_xt4_replacing(still, XT4_KEEP_LUMA), "kept luma bands stay stock");
    check(film_xt4_replacing(still, XT4_KEEP_CHROMA) == &card, "the chroma row is the recipe's");
    check(film_xt4_replacing(still, XT4_KEEP_CURVE) == &card, "the tone curves are the recipe's");
    still[SLOT] = 0;
    check(!film_xt4_recipe_for(still), "PROVIA's slot does not take a recipe on slot 2");

    check(!slot_computation(live, 3, &card), "a slot stock does not answer latches nothing");
    check(film_sims_slot_refused == refused + 1, "the refusal is counted");
    check(film_sims_active == 0, "a refused recipe is not active");
    check(!film_xt4_recipe_for(live), "the refused build stays stock");
    still[SLOT] = 2;
    check(film_xt4_recipe_for(still) == &card, "another profile's refusal leaves the still's latch");
}

/* film_image_diff (0x1309ea4): either flag, else slots 2..3 and 0xc..0xf. */
static void film_keyed(void)
{
    unsigned char *profile = profiles[0];
    unsigned int slot;

    profile[FLAG] = profile[FLAG2] = 0;
    for (slot = 0; slot < 0x100; slot++) {
        profile[SLOT] = (unsigned char)slot;
        check(film_xt4_film_keyed(profile) == ((slot >= 2 && slot <= 3) || (slot >= 0xc && slot <= 0xf)),
              "without a flag, film-keyed only for slots 2..3 and 0xc..0xf");
    }
    profile[SLOT] = 0;
    profile[FLAG] = 1;
    check(film_xt4_film_keyed(profile), "the film flag (+0x59) makes PROVIA's slot film-keyed");
    profile[FLAG] = 0;
    profile[FLAG2] = 1;
    check(film_xt4_film_keyed(profile), "the second flag (+0x4b) does too");
    profile[FLAG2] = 0;
}

/* The recipe layout the guides read (film-sims/walkthroughs/focal-keypad/tone.py): every field is bytes or halfwords, so
 * the host's layout is the camera's. */
static void layout(void)
{
    printf("size %zu channels %zu bounds %zu chroma %zu corrections %zu gains %zu points %zu keep %zu base %zu slot %zu\n",
           sizeof(struct xt4_film_recipe), offsetof(struct xt4_film_recipe, channels),
           offsetof(struct xt4_film_recipe, bounds), offsetof(struct xt4_film_recipe, chroma),
           offsetof(struct xt4_film_recipe, corrections), offsetof(struct xt4_film_recipe, gains),
           offsetof(struct xt4_film_recipe, points), offsetof(struct xt4_film_recipe, keep),
           offsetof(struct xt4_film_recipe, base), offsetof(struct xt4_film_recipe, slot));
}

int main(void)
{
    layout();
    built_ins();
    other_base();
    film_keyed();
    return 0;
}

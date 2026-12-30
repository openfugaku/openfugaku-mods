/* lib/films/xt4 chroma and luma-band stages: an added film's chroma row and luma bands, on the bodies whose builders
 * are reviewed (lib.json: xp4.target_sources; the X-S10 3.11, test_xs10_body.py).
 *
 * The X-S10's film_chroma_build (0x2132d70) and film_luma_band_build (0x2133278) take the X-T3's film-keyed path
 * (lib/films/xt3 processing.c) with the X-S10's profile fields. film_image_diff (0x1309ea4) passes profile +0x59
 * (film flag), +0x4b and the slot byte; without a flag it is true only for slots 2..3 and 0xc..0xf, so a build of
 * PROVIA's slot 0 without them reads one film-independent cfg row (0xe613 chroma, 0xe740 bands) and stays stock
 * (gate.c's film_xt4_film_keyed is that test). Alternate modes 1 and 2 read their own cfg rows; gate.c's
 * film_xt4_recipe_for already leaves them (and every slot but the recipe's) stock, and a recipe that keeps its
 * chroma or its luma bands (XT4_KEEP_CHROMA, XT4_KEEP_LUMA) leaves that stage stock.
 *
 *   film_chroma_build(profile, out): the row is the slot's (cfg through 0x265342c). A row outside 1..15 and
 *   profile +0x148 == 7 make stock write the identity; otherwise it calls film_chroma_base_read(row_out, row - 1),
 *   its only caller, then scales the row by the profile's COLOR bytes. The hook at the build's entry decides whether
 *   the recipe applies and remembers it; the base read writes the recipe's row (4 x s64, stock's read order +0, +8,
 *   +0xc, +4 of the row, which is FM_film_chroma_base's store order c0, c2, c3, c1), so COLOR keeps its effect.
 *   film_luma_band_build(profile, params): stock first, then the recipe's bands (enable at params + 4, four edges
 *   at +0x5c, five {correction, gain} halfword pairs at +0x60), only in the normal band mode (+0x7d 0, the
 *   slot-keyed table).
 *
 * Nothing here writes stored state. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/film_xt4.h"
#include "film_engine_xp4_profile_latches_chroma_target.generated.h"
#include "fm_film_recipe.h"

enum {
    PROFILE_BAND_MODE = 0x7d,       /* 0: the slot-keyed band table */
    PROFILE_IDENTITY_MATRIX = FILM_ENGINE_XP4_PROFILE_LATCHES_CHROMA_FILM_PROFILE_IDENTITY_MATRIX,
    IDENTITY_MATRIX_MODE = 7,       /* stock writes the identity chroma too */
    PARAMS_LUMA_ENABLE = 0x04, PARAMS_LUMA_EDGES = 0x5c, PARAMS_LUMA_PAIRS = 0x60
};

/* Diagnostics, read by the tests and the guides. */
volatile unsigned int film_sims_chroma_applied, film_sims_luma_applied;
extern volatile unsigned int film_sims_applied;

static const struct xt4_film_recipe *film_keyed_recipe(const unsigned char *profile, unsigned int keep)
{
    const struct xt4_film_recipe *recipe = film_xt4_replacing(profile, keep);

    return recipe && film_xt4_film_keyed(profile) ? recipe : 0;
}

/* The recipe of each chroma build in progress, for its base read, which has no profile argument. Live view's and the
 * still's builds run in different tasks, on different cores (latch.c), and a base read runs inside its own build, in
 * that build's task. So every build entry latches its answer (0 for none) under the running task's id, and the base
 * read takes the answer latched under its own task. dispatch_current_task (a target fact; on the X-S10 it is the
 * kernel's current-task id, 0 outside a task) names the task. A build outside a task latches nothing, and a base read
 * whose task has no entry (outside a task, or its entry reused) keeps stock's row: film_sims_chroma_unmatched counts
 * those. */
extern unsigned int dispatch_current_task(void);
static struct film_xt4_latches chroma_builds;
volatile unsigned int film_sims_chroma_unmatched;

typedef unsigned int stock2(unsigned int, unsigned int);
void film_chroma_build_hook_stock(void);
int film_chroma_build_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    const struct xt4_film_recipe *recipe = film_keyed_recipe(profile, XT4_KEEP_CHROMA);
    unsigned int task = dispatch_current_task();

    if (task)
        film_xt4_latch_set(&chroma_builds, (const void *)task,
                           recipe && profile[PROFILE_IDENTITY_MATRIX] != IDENTITY_MATRIX_MODE ? recipe : 0);
    return 0;
}
FM_HOOK_ENTRY_ARGS(film_chroma_build, film_chroma_build_hook);

void film_chroma_hook_stock(void);
int film_chroma_hook(unsigned int *args)
{
    long long *out = (long long *)args[0];
    const struct xt4_film_recipe *recipe = 0;
    unsigned int task = dispatch_current_task();

    if (!task || !film_xt4_latch_take(&chroma_builds, (const void *)task, &recipe)) {
        film_sims_chroma_unmatched++;
        return 0;
    }
    if (!recipe)
        return 0;
    FM_film_chroma_base(out, recipe->chroma);
    film_sims_chroma_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_chroma_base_read, film_chroma_hook);

void film_luma_hook_stock(void);
int film_luma_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *params = (unsigned char *)args[1];
    const struct xt4_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_luma_hook, stock2)(args[0], args[1]);
    recipe = film_keyed_recipe(profile, XT4_KEEP_LUMA);
    if (!recipe || profile[PROFILE_BAND_MODE])
        return 1;
    FM_film_luma_bands(params + PARAMS_LUMA_ENABLE, params + PARAMS_LUMA_EDGES,
                       (unsigned short *)(params + PARAMS_LUMA_PAIRS), recipe->luma, recipe->bounds,
                       recipe->corrections, recipe->gains);
    film_sims_luma_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_luma_band_build, film_luma_hook);

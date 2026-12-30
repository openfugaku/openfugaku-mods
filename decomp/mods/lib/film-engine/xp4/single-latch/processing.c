/* lib/films/xt3 processing: added films on the X-T3 5.11 (README.md).
 *
 * The added films are keys of the FILM SIMULATION choice over PROVIA (lib/films' xpp/choice.c):
 * the stored film stays PROVIA and nothing is spent in a stored value. An added film runs on
 * PROVIA's slot (0); a card film runs on the slot of its base, so every stage it does not
 * replace is stock's for that film. Stock maps a build's stored film to a slot
 * (film_slot_for_stored); the hook asks the look source, which answers a look only for stored
 * value 0 (PROVIA) while an added film is selected, and latches the answer. Later stages of the
 * builds the latch covers replace stock's data with the recipe's:
 *
 *   film_matrix_row_read   RGB matrix (9 x Q10), with stock's identity-row and scale adjustments
 *   film_curve_select      the three 31-knot tone curves (out + 0, 0x3e, 0x7c)
 *   film_chroma_base_read  chroma base row (4 x s13), before stock's COLOR scaling
 *   film_luma_band_build   luma bands (4 edges, 5 corrections, 5 gains)
 *   film_highlight_family_get  Highlight/Shadow curve family (only a recipe that names one)
 *
 * Only a profile whose slot byte is the recipe's and whose alternate-mode byte (+0x13a) is 0 takes the
 * recipe: the alternate modes (1, 2) read other cfg ids and bypass the film tables. The chroma
 * and luma stages also need the film-keyed path of stock (profile +0x57 or +0x4b set; else
 * stock reads one film-independent cfg id), and the luma stage the normal band mode (+0x7d 0).
 *
 * A card film's recipe may leave a group to stock (keep, film_xt3.h): that stage returns stock's
 * result. Nothing here writes stored state. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/fm_film_xp4_private.h"
#include "target/fm_film_look.h"
#include "fm_film_recipe.h"

enum {
    PROFILE_SLOT = 0x58,            /* slot byte stock's film_slot_for_stored wrote */
    PROFILE_SPECIAL = 0x13a,        /* 0: normal; 1 and 2: alternate cfg ids, left stock */
    PROFILE_IDENTITY_ROW = 0x4a,    /* 0x18: the first matrix row is identity */
    PROFILE_SCALE_MODE = 0x73,      /* 7: the matrix is scaled */
    PROFILE_SCALE_ON = 0x97,
    PROFILE_SCALE_STEP = 0x96,
    PROFILE_SCALE_OWN = 0x98
};

/* film_curve_select's output: 3 curves of 31 u16 at these offsets, then the 10-byte segment
 * header the curves were fitted on (the stock record header of every film in the registry). */
enum { CURVE_STRIDE = 0x3e, CURVE_HEADER = 0xba, SEGMENTS = 10 };
static const unsigned char standard_segments[SEGMENTS] = { 3, 3, 4, 5, 6, 6, 6, 7, 6, 6 };

/* Diagnostics, read by the tests. */
volatile unsigned int film_sims_slot_calls;
volatile unsigned int film_sims_applied;      /* builds that substituted data */
volatile unsigned int film_sims_chroma_applied;
volatile unsigned int film_sims_luma_applied;
volatile unsigned int film_sims_family_applied;
/* 0: no added film; index + 1 into xt3_film_recipes. */
volatile unsigned int film_sims_active;

/* The recipe latched by the last slot computation: the one the later stages act on. */
static const struct xt3_film_recipe *volatile latched;

/* A profile the latched recipe applies to. */
static const struct xt3_film_recipe *recipe_for(const unsigned char *profile)
{
    const struct xt3_film_recipe *recipe = latched;

    return recipe && profile[PROFILE_SLOT] == recipe->slot && profile[PROFILE_SPECIAL] == 0 ? recipe : 0;
}

/* The latched recipe, unless it leaves this group to the stock result (a card film's file did
 * not give it). */
static const struct xt3_film_recipe *replacing(const unsigned char *profile, unsigned int keep_bit)
{
    const struct xt3_film_recipe *recipe = recipe_for(profile);

    return recipe && !(recipe->keep & keep_bit) ? recipe : 0;
}

typedef unsigned int stock2(unsigned int, unsigned int);
void film_slot_hook_stock(void);

/* Latch `look` for the build and give it its recipe's slot; 0 without one, leaving the slot to stock. */
static int latch(unsigned char *slot, const FM_FilmLook *look)
{
    film_sims_slot_calls++;
    latched = look ? &look->recipe : 0;
    film_sims_active = look ? look->active : 0;
    if (!look)
        return 0;
    *slot = look->recipe.slot;
    return 1;
}

/* film_slot_for_stored(slot_out, stored): latch the selector's answer, which gives the slot;
 * without one the slot is stock's. A stored film other than PROVIA (stored 2 shares slot 0 with
 * it; README.md) clears the latch, as the selector answers 0 for it. */
int film_slot_hook(unsigned int *args)
{
    FM_FilmId film;
    return latch((unsigned char *)args[0], FM_FilmXp4_profileLook(args[1], args[-1], &film));
}
FM_HOOK_ENTRY_ARGS(film_slot_for_stored, film_slot_hook);

unsigned int FM_FilmXt3_bracketSlot(unsigned int out, unsigned int stored, unsigned int ordinal)
{
    FM_FilmId film;
    if (latch((unsigned char *)out, FM_FilmXp4_bracketLook(stored, ordinal, &film)))
        return out;
    return FM_ENTRY_ARGS_STOCK(film_slot_hook, stock2)(out, stored);
}

/* film_matrix_row_read(out, profile): stock first (it picks the row and reads it), then the
 * recipe's coefficients through the same two adjustments stock makes after reading a row:
 * profile +0x4a == 0x18 makes the first row identity, and +0x73 == 7 with +0x97 set scales
 * every coefficient by a percentage of the step at +0x96 (lib/film-recipe). out is
 * {u8 1, 9 x s16}. */
void film_matrix_hook_stock(void);
int film_matrix_hook(unsigned int *args)
{
    unsigned char *out = (unsigned char *)args[0];
    const unsigned char *profile = (const unsigned char *)args[1];
    const struct xt3_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_matrix_hook, stock2)(args[0], args[1]);
    recipe = replacing(profile, XT3_KEEP_MATRIX);
    if (!recipe)
        return 1;
    FM_film_matrix_substitute((short *)(out + 2), recipe->matrix, profile[PROFILE_IDENTITY_ROW] == 0x18,
                              FM_film_matrix_scale_percent(profile[PROFILE_SCALE_MODE], profile[PROFILE_SCALE_ON],
                                                           profile[PROFILE_SCALE_STEP], profile[PROFILE_SCALE_OWN]));
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_matrix_row_read, film_matrix_hook);

/* film_curve_select(profile, out): stock first, then the recipe's knots in all three channels
 * (a recipe without a curve per channel gives the one curve to each). Stock fills the segment
 * header of the film record it picked; a header other than the standard one belongs to a
 * curve the recipe's knots do not fit, so it stays stock. */
void film_curve_hook_stock(void);
int film_curve_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *out = (unsigned char *)args[1];
    const struct xt3_film_recipe *recipe;
    unsigned int i;

    args[0] = FM_ENTRY_ARGS_STOCK(film_curve_hook, stock2)(args[0], args[1]);
    recipe = replacing(profile, XT3_KEEP_CURVE);
    if (!recipe)
        return 1;
    for (i = 0; i < SEGMENTS; i++)
        if (out[CURVE_HEADER + i] != standard_segments[i])
            return 1;
    FM_film_tone_knots((unsigned short *)out, recipe->points, XT3_TONE_KNOTS);
    FM_film_tone_knots((unsigned short *)(out + CURVE_STRIDE), recipe->channels ? recipe->points2 : recipe->points,
                       XT3_TONE_KNOTS);
    FM_film_tone_knots((unsigned short *)(out + 2 * CURVE_STRIDE), recipe->channels ? recipe->points3 : recipe->points,
                       XT3_TONE_KNOTS);
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_curve_select, film_curve_hook);

/* The film-keyed path of the chroma and luma stages: stock's film_image_diff test
 * (0x119a8a4: profile +0x57 or +0x4b set, or a slot of 2, 3, 0xc..0xf) is true for the
 * recipes' slots (0, 1, 4..9) only through +0x57 or +0x4b; otherwise stock reads one film-independent cfg id. */
enum { PROFILE_FILM_FLAG = 0x57, PROFILE_FILM_FLAG2 = 0x4b, PROFILE_MODE_ROW = 0x4a,
       MODE_ROW_SHARED_CHROMA = 0x17, PROFILE_BAND_MODE = 0x7d };

static const struct xt3_film_recipe *film_keyed_recipe(const unsigned char *profile, unsigned int keep_bit)
{
    const struct xt3_film_recipe *recipe = replacing(profile, keep_bit);

    return recipe && (profile[PROFILE_FILM_FLAG] || profile[PROFILE_FILM_FLAG2]) ? recipe : 0;
}

/* Chroma: film_chroma_build(profile, out) calls film_chroma_base_read(row_out, row - 1) once,
 * on its path that reads a chroma row, and then applies the profile's scale bytes (COLOR) to
 * the row. film_chroma_base_read has no other caller. The hook at film_chroma_build's entry
 * decides from the profile whether the recipe applies and remembers that recipe (or none);
 * film_chroma_base_read takes it, writing the recipe's base row (4 x s64 at out), so COLOR and
 * the other adjustments keep their stock effect. Profile +0x4a == 0x17 makes stock share one
 * chroma row (cfg 0xa449) across slots, so it stays stock. Every build entry sets the
 * remembered recipe afresh and the base read consumes it, so a build that never reads a row
 * leaves nothing a later one could see. */
static const struct xt3_film_recipe *volatile chroma_recipe;

void film_chroma_build_hook_stock(void);
int film_chroma_build_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    const struct xt3_film_recipe *recipe = film_keyed_recipe(profile, XT3_KEEP_CHROMA);

    chroma_recipe = recipe && profile[PROFILE_MODE_ROW] != MODE_ROW_SHARED_CHROMA ? recipe : 0;
    return 0;
}
FM_HOOK_ENTRY_ARGS(film_chroma_build, film_chroma_build_hook);

void film_chroma_hook_stock(void);
int film_chroma_hook(unsigned int *args)
{
    long long *out = (long long *)args[0];
    const struct xt3_film_recipe *recipe = chroma_recipe;

    if (!recipe)
        return 0;
    chroma_recipe = 0;
    FM_film_chroma_base(out, recipe->chroma);
    film_sims_chroma_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_chroma_base_read, film_chroma_hook);

/* film_luma_band_build(profile, params): stock first, then the recipe's bands: enable at
 * params + 4, the four edges at +0x5c, then five {correction, gain} halfword pairs at +0x60.
 * Only the normal band mode (profile +0x7d 0, the slot-keyed table) takes them. */
enum { PARAMS_LUMA_ENABLE = 0x04, PARAMS_LUMA_EDGES = 0x5c, PARAMS_LUMA_PAIRS = 0x60 };

void film_luma_hook_stock(void);
int film_luma_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *params = (unsigned char *)args[1];
    const struct xt3_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_luma_hook, stock2)(args[0], args[1]);
    recipe = film_keyed_recipe(profile, XT3_KEEP_LUMA);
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

/* film_highlight_family_get(profile, index, family_out): stock first (the cfg value of the
 * slot's row, 0 when out of range 0x14), then the recipe's family when it names one. */
typedef unsigned int stock3(unsigned int, unsigned int, unsigned int);
void film_family_hook_stock(void);
int film_family_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *family = (unsigned char *)args[2];
    const struct xt3_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_family_hook, stock3)(args[0], args[1], args[2]);
    recipe = recipe_for(profile);
    if (recipe && recipe->highlight_family) {
        *family = recipe->highlight_family;
        film_sims_family_applied++;
        film_sims_applied++;
    }
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_highlight_family_get, film_family_hook);

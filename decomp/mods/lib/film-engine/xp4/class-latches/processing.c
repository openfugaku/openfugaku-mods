/* Added films on the bodies with one live-view profile (X-Pro3 2.00, X-T30 II 2.04), and on the X-E4 2.01, whose
 * routines the offsets below were first read from (lib/films/picker/xpro3-200-xp4/README.md).
 *
 * The added films are keys of the FILM SIMULATION choice over PROVIA (lib/films' xpp/choice.c): the stored film stays
 * PROVIA, so no added value reaches a settings bank, a custom slot or flash. Stock maps a build's stored film to a slot
 * (film_slot_for_stored); the hook asks the look source, which answers a recipe only for stored value 0 (PROVIA) while
 * an added film is selected, and latches the answer. A film that runs on another stock film's slot (its base: LEICA X
 * and KODAK GOLD 200 on CLASSIC CHROME, PORTRA 400 on PRO Neg. Std, CINESTILL 800T on ETERNA, SUPERIA 400 on CLASSIC
 * Neg.) has the slot computed for that base instead, so every stage this library does not replace (Highlight/Shadow
 * family, and for LEICA X the tone curves and luma bands) is the base film's stock data, as the X100F's KEEP_SLOT films
 * are. Later stages of the builds the latch covers replace stock's data with the recipe's:
 *
 *   film_matrix_row_read   RGB matrix (9 x Q10), with stock's identity and scale adjustments
 *   film_chroma_base_read  chroma base row (4 x Q10), before stock's COLOR scaling
 *   film_luma_band_build   luma bands (4 edges, 5 corrections, 5 gains), unless KEEP_LUMA
 *
 * The tone curves, and the tests stock makes before it reads a film's own rows, are the wired part's: curve-select
 * (film_curve_select and tone_shape_merge_build) or curve-channels (film_curve_channel_build).
 *
 * COLOR CHROME EFFECT / FX BLUE are not forced here: LEICA X's STRONG / STRONG are its defaults, written as real
 * stock settings when the film is picked or loaded (recipes/xpp, looks.c), so the user can change them.
 *
 * The profile offsets (REA) are in include/film_class_latches.h. Only a profile on the latched film's slot with
 * alternate mode 0 takes the recipe, and none while stock writes identity matrix and chroma.
 *
 * Nothing here writes stored state. */
#include "fm_event.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/fm_film_xp4_private.h"
#include "target/fm_film_look.h"
#include "include/film_class_latches.h"

/* Diagnostics, read by the tests and the emulator walks. */
volatile unsigned int film_sims_slot_calls;
volatile unsigned int film_sims_applied;      /* builds that substituted data */
volatile unsigned int film_sims_matrix_applied, film_sims_curve_applied;
volatile unsigned int film_sims_chroma_applied, film_sims_luma_applied;
/* 0: no added film; else the look's own number (FM_FilmLook.active). */
volatile unsigned int film_sims_active;

/* Live view's image-parameter profile: the static block every live build passes (film_slot_for_stored's slot_out is
 * profile + 0x5a). The still is built separately at capture, from the capture request's own profile, after the RAW is
 * in and before the RECC develop, and neither live view nor its builds are touched by it. The latch is kept per class
 * (live, other) so a live build and a still build on different cores never take each other's answer. */
#ifdef XP4_FILM_LIVE_PROFILE
#define IS_LIVE(profile) ((unsigned int)(profile) == (unsigned int)XP4_FILM_LIVE_PROFILE)    /* X-Pro3 2.00: 0x298d754 */
#else
extern unsigned char live_profile[];
#define IS_LIVE(profile) ((unsigned int)(profile) == (unsigned int)live_profile)
#endif

/* The recipe latched by the last slot computation of each class: the one the later stages of that class act on. */
static const struct xe4_film_recipe *volatile latched;          /* live builds */
static const struct xe4_film_recipe *volatile latched_other;    /* the still build (and any non-live build) */

volatile unsigned int film_sims_other_builds;       /* diagnostic: non-live (still) slot computations */

const struct xe4_film_recipe *film_class_recipe_for(const unsigned char *profile)
{
    const struct xe4_film_recipe *recipe = IS_LIVE(profile) ? latched : latched_other;

    return recipe && profile[PROFILE_SLOT] == recipe->slot && profile[PROFILE_SPECIAL] == 0 &&
           profile[PROFILE_IDENTITY] != 7 ? recipe : 0;
}

/* film_slot_for_stored(slot_out, stored): latch the selector's answer; a film with a base has
 * the slot of its base computed (stock runs with the base's stored value). A stored film other
 * than PROVIA clears the latch, as the selector answers 0 for it. Both callers pass the profile's
 * slot byte (profile + 0x5a) as slot_out. */
int film_slot_hook(unsigned int *args)
{
    int live = IS_LIVE(args[0] - PROFILE_SLOT);
    FM_FilmId film;
    const FM_FilmLook *look = FM_FilmXp4_look(args[1], live ? FM_FILM_LIVE_VIEW : FM_FILM_STILL, &film);
    const struct xe4_film_recipe *recipe = look ? &look->recipe : 0;

    /* A LUT film row: plain stock PROVIA, no recipe; the provider's lookup hook reads the row. */
    if (recipe && (recipe->keep & XE4_LUT_FILM)) {
        film_lut_selected = look->lut_row;
        args[1] = recipe->base;
        recipe = 0;
    } else {
        film_lut_selected = -1;
    }
    film_sims_slot_calls++;
    if (live) {
        FM_FilmXp4LiveBuilt_emit(&(struct FM_FilmXp4LiveBuilt){film_lut_selected});
        latched = recipe;
        film_sims_active = recipe ? look->active : 0;
    } else {
        latched_other = recipe;
        film_sims_other_builds++;
    }
    if (recipe)
        args[1] = recipe->base;
    return 0;
}
FM_HOOK_ENTRY_ARGS(film_slot_for_stored, film_slot_hook);

/* film_matrix_row_read(out, profile): stock first, then the recipe's coefficients through the
 * two adjustments stock makes after reading a row: +0x4a == 0x18 makes the first row identity,
 * and +0x6f == 7 with +0x93 set scales every coefficient by a percentage: 800 .. 100 for steps
 * 0..9 (+0x92), +0x94 for steps 10..12, else 100. out is {u8 valid, 9 x s16}. */
static const unsigned short matrix_scale[10] = { 800, 632, 503, 400, 316, 251, 200, 158, 126, 100 };

static int matrix_scale_of(const unsigned char *profile)
{
    unsigned int step = profile[PROFILE_SCALE_STEP];

    if (profile[PROFILE_SCALE_MODE] != 7 || !profile[PROFILE_SCALE_ON])
        return 0;
    if (step < 10)
        return matrix_scale[step];
    return step <= 12 ? profile[PROFILE_SCALE_OWN] : 100;
}

typedef unsigned int stock2(unsigned int, unsigned int);
void film_matrix_hook_stock(void);
int film_matrix_hook(unsigned int *args)
{
    unsigned char *out = (unsigned char *)args[0];
    const unsigned char *profile = (const unsigned char *)args[1];
    const struct xe4_film_recipe *recipe;
    unsigned int i;
    int value[9], scale;

    args[0] = FM_ENTRY_ARGS_STOCK(film_matrix_hook, stock2)(args[0], args[1]);
    recipe = film_class_recipe_for(profile);
    if (!recipe || !film_class_matrix_keyed(profile))
        return 1;
    for (i = 0; i < 9; i++)
        value[i] = recipe->matrix[i];
    if (profile[PROFILE_IDENTITY_ROW] == 0x18) {
        value[0] = 0x400;
        value[1] = value[2] = 0;
    }
    if ((scale = matrix_scale_of(profile)))
        for (i = 0; i < 9; i++)
            value[i] = value[i] * scale / 100;
    for (i = 0; i < 9; i++)
        *(short *)(out + 2 + 2 * i) = (short)value[i];
    out[0] = 1;
    film_sims_matrix_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_matrix_row_read, film_matrix_hook);

/* Chroma: film_chroma_build(profile, out) calls film_chroma_base_read(row_out, row - 1) once, on
 * its path that reads a chroma row (film_chroma_row_select: film_image_diff true, alternate mode
 * 0, +0x144 != 7), then applies the profile's scale bytes (COLOR) to the row.
 * film_chroma_base_read has no other caller. The hook at film_chroma_build's entry decides from
 * the profile whether the recipe applies and remembers it; film_chroma_base_read takes it and
 * writes the recipe's base row (4 x s64 at out, stock's read order +0, +8, +0xc, +4 of the id
 * row, i.e. store order c0, c2, c3, c1), so COLOR and the other adjustments keep their stock
 * effect. Every build entry sets the remembered recipe afresh and the read consumes it. */
/* Per class (live, other), with the build's stack position: film_chroma_base_read has no profile argument, so it takes
 * the recipe of the build whose film_chroma_build entry is just above it on the same stack (its caller's frame). */
static const struct xe4_film_recipe *volatile chroma_recipe[2];
static volatile unsigned int chroma_sp[2];
enum { CHROMA_FRAME_SPAN = 0x1000 };

void film_chroma_build_hook_stock(void);
int film_chroma_build_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    const struct xe4_film_recipe *recipe = film_class_recipe_for(profile);
    unsigned int c = !IS_LIVE(profile);

    chroma_sp[c] = (unsigned int)args;
    chroma_recipe[c] = recipe && film_class_chroma_keyed(profile) ? recipe : 0;
    return 0;
}
FM_HOOK_ENTRY_ARGS(film_chroma_build, film_chroma_build_hook);

void film_chroma_hook_stock(void);
int film_chroma_hook(unsigned int *args)
{
    long long *out = (long long *)args[0];
    unsigned int sp = (unsigned int)args, c;
    const struct xe4_film_recipe *recipe = 0;

    for (c = 0; c < 2; c++)
        if (chroma_sp[c] - sp < CHROMA_FRAME_SPAN) {
            recipe = chroma_recipe[c];
            chroma_recipe[c] = 0;
            break;
        }
    if (!recipe)
        return 0;
    out[0] = recipe->chroma[0];
    out[1] = recipe->chroma[2];
    out[2] = recipe->chroma[3];
    out[3] = recipe->chroma[1];
    film_sims_chroma_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_chroma_base_read, film_chroma_hook);

/* film_luma_band_build(profile, params): stock first, then the recipe's bands: enable at
 * params + 4, the four edges at +0x5c, then five {correction, gain} halfword pairs at +0x60
 * (the X-E4 writes the same layout as the X-T3). Only the normal band mode (+0x79 0, the
 * slot-keyed table) takes them; KEEP_LUMA leaves the base's bands. */
enum { PARAMS_LUMA_ENABLE = 0x04, PARAMS_LUMA_EDGES = 0x5c, PARAMS_LUMA_PAIRS = 0x60 };

void film_luma_hook_stock(void);
int film_luma_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *params = (unsigned char *)args[1];
    const struct xe4_film_recipe *recipe;
    unsigned int i;

    args[0] = FM_ENTRY_ARGS_STOCK(film_luma_hook, stock2)(args[0], args[1]);
    recipe = film_class_recipe_for(profile);
    if (!recipe || !film_class_luma_keyed(profile) || (recipe->keep & XE4_KEEP_LUMA) || profile[PROFILE_BAND_MODE])
        return 1;
    params[PARAMS_LUMA_ENABLE] = recipe->luma;
    for (i = 0; i < 4; i++)
        params[PARAMS_LUMA_EDGES + i] = recipe->bounds[i];
    for (i = 0; i < 5; i++) {
        unsigned short *pair = (unsigned short *)(params + PARAMS_LUMA_PAIRS + 4 * i);
        pair[0] = (unsigned short)recipe->corrections[i];
        pair[1] = recipe->gains[i];
    }
    film_sims_luma_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_luma_band_build, film_luma_hook);

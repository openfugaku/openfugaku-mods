/* The tone curves of an added film where stock's film_curve_select writes all three channels (X-Pro3 2.00, X-E4 2.01),
 * and LEICA X's Highlight.
 *
 *   film_curve_select      the three 31-knot tone curves (out + 0, 0x3e, 0x7c), unless KEEP_CURVE
 *   tone_shape_merge_build Highlight -1 on top of the camera's (LEICA X; FILM-LOOKS.md, additive)
 *
 * Nothing here writes stored state. */
#include "x70mod.h"
#include "fm_hook.h"
#include "../include/film_class_latches.h"

/* Stock's own path tests: film_profile_keyed(film flag, +0x4b) chooses the slot-keyed matrix
 * row; film_image_diff(film flag, +0x4b, slot) the slot-keyed chroma row and luma bands. */
extern char film_profile_keyed[], film_image_diff[];
typedef int keyed2(unsigned int, unsigned int);
typedef int keyed3(unsigned int, unsigned int, unsigned int);

int film_class_matrix_keyed(const unsigned char *profile)
{
    return ((keyed2 *)film_profile_keyed)(profile[PROFILE_FILM_FLAG], profile[PROFILE_FILM_FLAG2]);
}

int film_class_chroma_keyed(const unsigned char *profile)
{
    return ((keyed3 *)film_image_diff)(profile[PROFILE_FILM_FLAG], profile[PROFILE_FILM_FLAG2], profile[PROFILE_SLOT]);
}

int film_class_luma_keyed(const unsigned char *profile)
{
    return film_class_chroma_keyed(profile);
}

typedef unsigned int stock2(unsigned int, unsigned int);
/* film_curve_select(profile, out): stock first, then the recipe's knots in all three channels
 * (a recipe without a curve per channel gives the one curve to each). Only stock's film path
 * (film flag set) with the header the knots were fitted on takes them; KEEP_CURVE leaves the
 * base's curves. */
void film_curve_hook_stock(void);
int film_curve_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *out = (unsigned char *)args[1];
    const struct xe4_film_recipe *recipe;
    unsigned int i;

    args[0] = FM_ENTRY_ARGS_STOCK(film_curve_hook, stock2)(args[0], args[1]);
    recipe = film_class_recipe_for(profile);
    if (!recipe || (recipe->keep & XE4_KEEP_CURVE) || !profile[PROFILE_FILM_FLAG])
        return 1;
    for (i = 0; i < SEGMENTS; i++)
        if (out[CURVE_HEADER + i] != recipe->segments[i])
            return 1;
    for (i = 0; i < XE4_TONE_KNOTS; i++) {
        ((unsigned short *)out)[i] = recipe->points[i];
        ((unsigned short *)(out + CURVE_STRIDE))[i] = recipe->channels ? recipe->points2[i] : recipe->points[i];
        ((unsigned short *)(out + 2 * CURVE_STRIDE))[i] = recipe->channels ? recipe->points3[i] : recipe->points[i];
    }
    film_sims_curve_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_curve_select, film_curve_hook);

/* LEICA X's Highlight -1 (XE4_HIGHLIGHT_LOWER, the X100F's HIGHLIGHT_LOWER): the merged Highlight/Shadow tone
 * shape (tone_shape_merge_build 0x1fec144, profile r0, context r1, out r2) reads the camera's sliders through
 * 0x1febda0: profile +0x54 shadow and +0x53 highlight when context byte 2 is 0 (else a preset's cfg values).
 * The slider codes are the conversion table's column 2 (0x14bb510: 4..16 for -2..+4 in half steps, 8 = 0),
 * so one step is 2. FILM-LOOKS.md (additive, 2026-11-18): for the build only, the highlight byte is the
 * camera's one step lower (the film's -1 plus the user's offset, which the TONE CURVE row shows from 0; -2 stays -2,
 * the lowest code), and stock's own value is put back after: nothing outlives the call. */
enum { PROFILE_HIGHLIGHT = 0x53, PROFILE_SHADOW = 0x54, CONTEXT_PRESET = 2 };
volatile unsigned int film_sims_highlight_applied;

static unsigned int lowered_highlight(unsigned int stock)
{
    return stock >= XE4_HIGHLIGHT_LOWEST + XE4_HIGHLIGHT_STEP ? stock - XE4_HIGHLIGHT_STEP : XE4_HIGHLIGHT_LOWEST;
}

#ifdef XP4_FILM_TONE_SLIDER_READ
/* X-Pro3 2.00: tone_shape_merge_build is inlined into its caller tone_shape_merge_caller 0x1f22a3c (the X-E4
 * 0x1fec274), which calls the slider reader tone_shape_slider_read 0x1f227b8 (profile r0, context r1, shadow out r2,
 * highlight out r3; the X-E4 0x1febda0 instruction for instruction) once, at 0x1f22b70; that is the reader's only
 * caller, as 0x1fec198 in the X-E4 merge is 0x1febda0's. The reader's first instruction uses ip, so the call is
 * redirected instead of the entry. For a LEICA X build the redirect answers with the highlight one step lower: the
 * X-E4 merge hook's effect, without writing the profile. Any other call goes to stock's reader. */
volatile unsigned int film_sims_highlight_code;
extern void tone_shape_slider_read(const unsigned char *profile, const unsigned char *context, unsigned char *shadow,
                                   unsigned char *highlight);
extern char tone_shape_merge_caller[];
static void film_tone_slider_call(const unsigned char *profile, const unsigned char *context, unsigned char *shadow,
                                  unsigned char *highlight)
{
    const struct xe4_film_recipe *recipe = film_class_recipe_for(profile);

    if (!recipe || !(recipe->keep & XE4_HIGHLIGHT_LOWER) || context[CONTEXT_PRESET]) {
        tone_shape_slider_read(profile, context, shadow, highlight);
        return;
    }
    *shadow = profile[PROFILE_SHADOW];
    film_sims_highlight_code = profile[PROFILE_HIGHLIGHT];      /* diagnostic: the camera's own code (tests) */
    *highlight = (unsigned char)lowered_highlight(profile[PROFILE_HIGHLIGHT]);
    film_sims_highlight_applied++;
}
enum { TONE_SLIDER_CALL = 0x134 };     /* 0x1f22b70: bl tone_shape_slider_read */
FM_HOOK_BL((unsigned int)tone_shape_merge_caller + TONE_SLIDER_CALL, film_tone_slider_call);
#else
typedef unsigned int stock3(unsigned int, unsigned int, unsigned int);
void film_tone_shape_hook_stock(void);
int film_tone_shape_hook(unsigned int *args)
{
    unsigned char *profile = (unsigned char *)args[0];
    const unsigned char *context = (const unsigned char *)args[1];
    const struct xe4_film_recipe *recipe = film_class_recipe_for(profile);
    unsigned char stock;

    if (!recipe || !(recipe->keep & XE4_HIGHLIGHT_LOWER) || context[CONTEXT_PRESET])
        return 0;
    stock = profile[PROFILE_HIGHLIGHT];
    profile[PROFILE_HIGHLIGHT] = (unsigned char)lowered_highlight(stock);
    args[0] = FM_ENTRY_ARGS_STOCK(film_tone_shape_hook, stock3)(args[0], args[1], args[2]);
    profile[PROFILE_HIGHLIGHT] = stock;
    film_sims_highlight_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(tone_shape_merge_build, film_tone_shape_hook);
#endif

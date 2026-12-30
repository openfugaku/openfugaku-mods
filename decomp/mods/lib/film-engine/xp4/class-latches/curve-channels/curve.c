/* The tone curves of an added film on the X-T30 II 2.04, whose film_curve_channel_build has the output of the X-T4's
 * curve fill, not film_curve_select's arguments. Only the ordinary film branch is hooked: its parent (0x20855ec) keeps
 * the forced-record paths selected by store bytes 0xb5, 0x2019e and 0x2019f. 0x208475c reads the three channels at +0,
 * +0x3e and +0x7c and the second record's segment header at +0xba.
 *
 * Nothing here writes stored state. */
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_film_recipe.h"
#include "../include/film_class_latches.h"

/* film_image_diff is not located on this body. The matrix and luma builders read the film's own rows on their normal
 * path; the chroma builder does except with identity row 0x17, which stock bypasses. */
enum { CHROMA_BYPASS_ROW = 0x17 };
int film_class_matrix_keyed(const unsigned char *profile) { (void)profile; return 1; }
int film_class_chroma_keyed(const unsigned char *profile) { return profile[PROFILE_IDENTITY_ROW] != CHROMA_BYPASS_ROW; }
int film_class_luma_keyed(const unsigned char *profile) { (void)profile; return 1; }

/* film_curve_channel_build(profile, row, dynamic range, out): stock first, then the recipe's knots, only with the
 * header they were fitted on. */
typedef unsigned int stock4(unsigned int, unsigned int, unsigned int, unsigned int);
void film_curve_hook_stock(void);
int film_curve_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *out = (unsigned char *)args[3];
    const struct xe4_film_recipe *recipe;
    unsigned int i;

    args[0] = FM_ENTRY_ARGS_STOCK(film_curve_hook, stock4)(args[0], args[1], args[2], args[3]);
    recipe = film_class_recipe_for(profile);
    if (!recipe || (recipe->keep & XE4_KEEP_CURVE) || !profile[PROFILE_FILM_FLAG])
        return 1;
    for (i = 0; i < SEGMENTS; i++)
        if (out[CURVE_HEADER + i] != recipe->segments[i])
            return 1;
    FM_film_tone_knots((unsigned short *)out, recipe->points, XE4_TONE_KNOTS);
    FM_film_tone_knots((unsigned short *)(out + CURVE_STRIDE), recipe->channels ? recipe->points2 : recipe->points,
                       XE4_TONE_KNOTS);
    FM_film_tone_knots((unsigned short *)(out + 2 * CURVE_STRIDE), recipe->channels ? recipe->points3 : recipe->points,
                       XE4_TONE_KNOTS);
    film_sims_curve_applied++;
    film_sims_applied++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_curve_channel_build, film_curve_hook);

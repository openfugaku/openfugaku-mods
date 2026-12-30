/* The recipe in use for other mods (lib/recipe-in-use) on X-Processor 4.
 *
 * The settings are the camera's own values now (RecipesXp4_readCurrent). The name is the last applied recipe's,
 * marked edited once these values are not the ones it left (RecipesXp4_nameOfSettings, which the caller's task may
 * ask while the UI task applies a recipe); none before the first recipe. A setting the body cannot
 * report here stays absent: the added films, custom white balance 3, halation, D RANGE PRIORITY, mist
 * and tone effects, and a Kelvin white balance where recipes has no Kelvin (the X-S10 3.11). */
#include "recipes_xp4.h"
#include "fm_recipe_in_use.h"

/* The lists of fm_recipe_in_use.h: DR 1/2/3 = 100/200/400, 0 AUTO; the white balance index of its list is
 * RecipesXp4_WB_* up to Kelvin (10); custom 3 has no name there. */
void RecipesXp4_describe(struct FM_RecipeInUse *f, const RecipesXp4_Recipe *r, const char *name, int edited)
{
    unsigned int p = r->present;
    f->name = name;
    f->edited = name && edited;
    f->tones_in_tenths = 1;
    f->film = p & RecipesXp4_FILM ? r->film_name : 0;
    f->dynamic_range = !(p & RecipesXp4_DR) ? FM_RECIPE_ABSENT : r->dr == 100 ? 1 : r->dr == 200 ? 2 : r->dr == 400 ? 3 : 0;
    if (p & RecipesXp4_WB && r->wb < RecipesXp4_WB_KELVIN) f->white_balance = r->wb;
    if (p & RecipesXp4_WB && r->wb == RecipesXp4_WB_KELVIN && p & RecipesXp4_KELVIN) {
        f->white_balance = RecipesXp4_WB_KELVIN;
        f->kelvin = r->kelvin;
    }
    f->red = p & RecipesXp4_SHIFT ? r->shift_r : FM_RECIPE_ABSENT;
    f->blue = p & RecipesXp4_SHIFT ? r->shift_b : FM_RECIPE_ABSENT;
    /* tones_in_tenths: the tenths fields keep half steps (+1.5 is 15); whole steps scale by 10. */
    f->highlight = p & RecipesXp4_HIGHLIGHT_TENTHS ? r->highlight_tenths
        : p & RecipesXp4_HIGHLIGHT ? r->highlight * 10 : FM_RECIPE_ABSENT;
    f->shadow = p & RecipesXp4_SHADOW_TENTHS ? r->shadow_tenths
        : p & RecipesXp4_SHADOW ? r->shadow * 10 : FM_RECIPE_ABSENT;
    f->color = p & RecipesXp4_COLOR ? r->color : FM_RECIPE_ABSENT;
    f->sharpness = p & RecipesXp4_SHARPNESS ? r->sharpness : FM_RECIPE_ABSENT;
    f->noise_reduction = p & RecipesXp4_NR ? r->nr : FM_RECIPE_ABSENT;
    if (p & RecipesXp4_GRAIN) {
        f->grain_roughness = r->grain;
        f->grain_size = r->grain_large;
        f->grain_size_unknown = r->grain_size_unknown;
    }
    if (p & RecipesXp4_CHROME) f->chrome_effect = r->chrome;
    if (p & RecipesXp4_CHROME_BLUE) f->chrome_blue = r->chrome_blue;
}

static void in_use(const struct FM_RecipeInUseQuery *query)
{
    /* The answer's texts are pointers into these: one workspace, for the caller's task. */
    static RecipesXp4_Recipe current;
    static char name[RECIPES_XP4_NAME_MAX + 1];
    int edited;
    (void)RecipesXp4_readCurrent(&current);
    const char *loaded = RecipesXp4_nameOfSettings(&current, name, &edited) ? name : 0;
    RecipesXp4_describe(query->recipe, &current, loaded, edited);
}
FM_ON(FM_RecipeInUseQuery, in_use);

#include "fm_recipe_in_use.h"
#include <string.h>

FM_EVENT_DEFINE(FM_RecipeInUseQuery);
FM_EVENT_DEFINE(FM_RecipeNameQuery);

void FM_RecipeInUse_read(struct FM_RecipeInUse *out)
{
    memset(out, 0, sizeof *out);
    out->dynamic_range = out->white_balance = FM_RECIPE_ABSENT;
    out->red = out->blue = FM_RECIPE_ABSENT;
    out->highlight = out->shadow = out->color = FM_RECIPE_ABSENT;
    out->sharpness = out->noise_reduction = FM_RECIPE_ABSENT;
    FM_RecipeInUseQuery_emit(&(struct FM_RecipeInUseQuery){out});
}

const char *FM_RecipeInUse_name(void)
{
    const char *name = NULL;
    FM_RecipeNameQuery_emit(&(struct FM_RecipeNameQuery){&name});
    return name;
}

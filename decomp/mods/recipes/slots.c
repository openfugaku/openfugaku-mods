/* C1 to C7 for other mods (lib/recipe-in-use, fm_recipe_slots.h): the Q
 * menu's and Fn's own path selects one. */
#include "fm_recipe_slots.h"
#include "recipes.h"

static void slots_asked(const struct FM_RecipeSlotsQuery *query)
{
    query->slots->present = true;
    query->slots->idle = recipes_status.ready && !recipes_status.busy;
    query->slots->selected = recipes_status.active;
}
FM_ON(FM_RecipeSlotsQuery, slots_asked);

static void name_asked(const struct FM_RecipeSlotNameQuery *query)
{
    const struct recipe *recipe = recipes_pinned_recipe(query->slot);
    if (recipe) *query->name = recipe->name;
}
FM_ON(FM_RecipeSlotNameQuery, name_asked);

static void select_asked(const struct FM_RecipeSlotSelectAsked *asked)
{
    *asked->result = recipes_recall_commit_notify((unsigned int)asked->slot - 1, asked->done);
}
FM_ON(FM_RecipeSlotSelectAsked, select_asked);

#include "fm_recipe_slots.h"

FM_EVENT_DEFINE(FM_RecipeSlotsQuery);
FM_EVENT_DEFINE(FM_RecipeSlotNameQuery);
FM_EVENT_DEFINE(FM_RecipeSlotSelectAsked);

struct FM_RecipeSlots FM_RecipeSlots_read(void)
{
    struct FM_RecipeSlots slots = {false, false, 0};
    FM_RecipeSlotsQuery_emit(&(struct FM_RecipeSlotsQuery){&slots});
    return slots;
}

const char *FM_RecipeSlots_name(int slot)
{
    const char *name = 0;
    if (slot >= 1 && slot <= FM_RECIPE_SLOTS)
        FM_RecipeSlotNameQuery_emit(&(struct FM_RecipeSlotNameQuery){slot, &name});
    return name && name[0] ? name : 0;
}

int FM_RecipeSlots_select(int slot, FM_RecipeSlotSelected done)
{
    int result = -1;
    if (slot >= 1 && slot <= FM_RECIPE_SLOTS)
        FM_RecipeSlotSelectAsked_emit(&(struct FM_RecipeSlotSelectAsked){slot, done, &result});
    return result;
}

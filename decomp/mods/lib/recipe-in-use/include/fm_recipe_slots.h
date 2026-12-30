#ifndef FM_RECIPE_SLOTS_H
#define FM_RECIPE_SLOTS_H

#include <stdbool.h>

#include "fm_event.h"

/* The recipes the camera keeps in C1 to C7: which one is selected, and
 * selecting one, for a feature that keeps a recipe in use. The recipes mod
 * answers; in an image without it, or on a body whose recipes do not answer,
 * there are no slots. A slot is 1 to 7. */
enum { FM_RECIPE_SLOTS = 7 };

struct FM_RecipeSlots {
    bool present;       /* the image has slots to select */
    bool idle;          /* the recipes are read, and nothing is being read, written or selected */
    int selected;       /* 1 to 7, or 0 for none of them */
};
struct FM_RecipeSlotsQuery { struct FM_RecipeSlots *slots; };
FM_EVENT(FM_RecipeSlotsQuery, FM_EVENT_TASK, "caller's task", 0, 0);
struct FM_RecipeSlots FM_RecipeSlots_read(void);

/* The name of the recipe in a slot, or NULL when it has none. Valid until the
 * recipes change. */
struct FM_RecipeSlotNameQuery { int slot; const char **name; };
FM_EVENT(FM_RecipeSlotNameQuery, FM_EVENT_TASK, "caller's task", 0, 0);
const char *FM_RecipeSlots_name(int slot);

/* Select a slot's recipe as the menus do, on the UI task. Negative when it is
 * refused; otherwise done, which may be NULL, is told once on the UI task,
 * during the call or after it: 0 once the recipe is in effect, or negative. */
typedef void (*FM_RecipeSlotSelected)(int result);
struct FM_RecipeSlotSelectAsked { int slot; FM_RecipeSlotSelected done; int *result; };
FM_EVENT(FM_RecipeSlotSelectAsked, FM_EVENT_TASK, "UI task", 0, 0);
int FM_RecipeSlots_select(int slot, FM_RecipeSlotSelected done);

#endif

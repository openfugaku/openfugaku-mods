/* What SETTINGS.JSN keeps about recipe files: "recipes", the files assigned to
 * C1 to C7 and the one selected for shooting, and "recipe_marks", lists of
 * file names. An SD card carries both between cameras. */
#ifndef FM_RECIPE_PLACES_H
#define FM_RECIPE_PLACES_H

#include "fm_recipe_names.h"
#include "fm_settings_recipe_places.h"

#define FM_RECIPE_SLOTS 7

/* The file of C1 to C7 (slot 1 to 7), empty for none; NULL for another slot. */
char *FM_RecipePlaces_slot(settings_recipes_t *, int slot);
/* 0, or -22 for a section that is not one or names another kind of file. A
 * CURRENT that is no file name reads as none. */
int FM_RecipePlaces_decode(const char *text, int length, settings_recipes_t *);

enum FM_RecipeMark { FM_RECIPE_FAVORITES, FM_RECIPE_HIDDEN, FM_RECIPE_ORDER, FM_RECIPE_MARKS };
/* Calls `add` for each name of the lists in `wanted` (bit 1 << mark); a negative
 * answer ends the reading and is returned. -22 for a section that is not one
 * or a name that is no recipe file's, -28 for a list longer than `names`,
 * the caller's workspace for one list. */
int FM_RecipeMarks_decode(const char *text, int length, unsigned int wanted, char *names, int capacity,
                          int (*add)(enum FM_RecipeMark, const char *file));

#endif

#ifndef FM_RECIPE_QR_XP4_DOCUMENT_H
#define FM_RECIPE_QR_XP4_DOCUMENT_H

#include "../../recipes/xp4/recipes_xp4.h"

/* The settings a recipe holds as a recipe document (compact JSON of lib/settings' recipe schema), named `name`.
 * Every setting is written, at its default too. The document's length, or 0 when it does not fit or when a setting
 * the camera uses was not reported (a white balance with no recipe value, KELVIN without its temperature): an
 * importer would fill in the default for it. */
int FM_RecipeQr_document(char *out, int capacity, const RecipesXp4_Recipe *settings, const char *name);

#endif

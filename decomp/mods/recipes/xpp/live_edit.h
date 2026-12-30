#ifndef RECIPES_LIVE_EDIT_H
#define RECIPES_LIVE_EDIT_H

#include "../../lib/focal-editor/include/editor_list.h"
#include "../../lib/focal-editor/include/editor_live.h"
#include "recipe.h"
#include "recipes_xpp.h"

extern const struct FM_EditorLiveOps FM_Recipes_liveOps;
/* The recipe list's: over live view, and in playback, which has no screen for QR codes and imports. */
extern const struct FM_EditorListOps FM_Recipes_listOps, FM_Recipes_photoListOps;

/* catalog.c: a recipe's fields to and from its document. */
void rx_to_settings(settings_recipe_t *s, const struct rx_recipe *r);
void rx_from_settings(struct rx_recipe *r, const settings_recipe_t *s);
/* menu.c: the settings changed; the loaded recipe's mark and the rows are read again. */
void rx_settings_edited(void);
/* The recipe the editor leaves the camera with, or -1; rx_settings_edited follows. */
void rx_editor_loaded(int recipe);

#endif

#ifndef FOCALIZED_MENU_RECIPE_EDITOR_H
#define FOCALIZED_MENU_RECIPE_EDITOR_H

#include <stdint.h>

#include "fm_menu.h"

struct x70_menu_row;
struct FM_RecipeEditorHost;

/* A shooting-menu entry identifies either a stock action or a carried
 * custom value. A setting's page opens on its first carried value. */
struct Focalized_RecipeEntry {
    FM_ActionId action;
    int custom;
};
struct Focalized_RecipeEntry Focalized_recipeEditorEntry(const struct FM_MenuNode *node);
int Focalized_recipeEditorStockView(const struct x70_menu_row *row, struct FM_MenuNode *node);
void Focalized_editorDeclaredView(struct FM_MenuNode *node);

/* The body's stock text and row icons for the recipe editor's rows. */
const struct FM_RecipeEditorHost *Focalized_recipeEditorHost(void);
FM_MenuId Focalized_recipeEditorFilmRow(void);
/* The column's marks (enum Focal_AdjustmentOptions), from the ui section of
 * FUJIMOD/SETTINGS.JSN. */
uint8_t Focalized_recipeEditorOptions(void);

#endif

/* SHOW QR CODE on the X-Processor 4: the settings in use (those of the selected custom setting at C1-C7) as a
 * recipe, read back through recipes/xp4, on Focalized UI's page. Nothing is written to the camera or the SD card. */
#include "document.h"
#include "../share.h"
#include "../xpp/page.h"
#include "x70_lifetime.h"
#include "x70_menu.h"

extern int Focalized_xt3RootMenuUp(void);

/* The page exists only on Focalized UI's menu: stock's own menu, which can list the row too, shows nothing. */
static int show(const struct x70_menu_item *item, int event)
{
    RecipesXp4_Recipe settings;
    char name[RECIPES_XP4_NAME_MAX + 1];
    char *json;
    int length = 0, edited;
    (void)item;
    (void)event;
    if (!Focalized_xt3RootMenuUp() || !FM_RecipeQr_open()) return 0;
    json = x70_malloc(FM_RECIPE_QR_MAX_JSON_BYTES + 1);
    if (json) {
        (void)RecipesXp4_readCurrent(&settings);
        length = FM_RecipeQr_document(json, FM_RECIPE_QR_MAX_JSON_BYTES + 1, &settings,
                                      RecipesXp4_nameOfSettings(&settings, name, &edited) && !edited
                                          ? name : "Custom");
    }
    FM_RecipeQr_present(length ? json : 0, length);
    x70_free(json);
    return 0;
}

/* On the I.Q. tab after RECIPES (0x1e0) and RECIPE IN EXIF (0x1e1). */
extern struct x70_menu_node ui_shooting_menu_node;
X70_MENU_ITEM(recipe_qr_show_item, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = 0x1e2, .label = "SHOW QR CODE", .activate = show,
};

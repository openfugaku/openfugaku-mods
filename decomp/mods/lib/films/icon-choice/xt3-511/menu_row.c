/* FUJIMOD > FILM ICONS on the X-T3 5.11: STOCK / TILES / FRAMES, the X70 and X100F row (key 7 on
 * the FUJIMOD page) over film_icons.c's pack switch. Choosing a pack stores it in the row's value,
 * applies it at once on the `ui` task (63 data words, no allocation: the blobs are static) and
 * requests the save of the "film_icons" SETTINGS.JSN section. The option popup shows the names
 * only, as on the X100F. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "film_xt3_packs.h"

extern const struct x70_menu_item fujimod_page_item;
extern struct x70_settings_file film_icons_settings;
extern volatile int film_icon_pack;
void film_xt3_icon_pack_select(unsigned int pack);

/* Names are the saved values (film_icons.c); the order is the packs'. */
static const struct x70_setting_choice choices[] = {
    {"stock", 0, 0}, {"tiles", 1, 0}, {"frames", 2, 0}, {0, 0, 0}};
static const char *const labels[] = {"STOCK", "TILES", "FRAMES"};
typedef char film_icons_choice_count[sizeof labels / sizeof *labels == FILM_XT3_PACKS + 1 ? 1 : -1];

static void changed(int value)
{
    if (value >= 0 && value <= FILM_XT3_PACKS) film_xt3_icon_pack_select((unsigned int)value);
}

X70_MENU_ITEM(film_icons_item, VALUE) = {
    .parent_item = &fujimod_page_item, .key = 7, .label = "FILM ICONS",
    .file = &film_icons_settings, .value = &film_icon_pack,
    .choices = choices, .choice_labels = labels, .changed = changed,
};

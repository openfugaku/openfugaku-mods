#include "x70mod.h"
#include "fm_event.h"
#include "fm_menu_stock.h"
#include "fm_stock_film_picker.h"

_Static_assert(sizeof(struct fm_menu_film_shadow) <= FM_STOCK_FILM_SHADOW_BYTES, "film shadow capacity");

static struct fm_menu_film_shadow *film_shadow;

static struct fm_menu_node *enter_film(struct fm_menu_node *node, const struct fm_menu_node *active,
                                       const struct fm_menu_row *siblings)
{
    struct FM_StockFilmPicker picker;
    /* Direct registry entry never selects a shadow. For nested entry, the
     * compacted parent already points to the correct child shadow. */
    if (!node || !node->parent ||
        node->parent != active || node->parent->children != siblings ||
        !FM_StockSettingsXp5FilmPicker(node->index, node->setting, &picker))
        return node;

    struct fm_menu_film_shadow *candidate = picker.shadow;
    if (!fm_menu_film_filter(candidate, node, picker.settings, picker.hidden,
                             picker.protected, picker.family_cursor))
        return node;
    film_shadow = candidate;
    return &candidate->nodes[0];
}

static struct fm_menu_node *lookup_film(int index, const struct fm_menu_node *active)
{
    return fm_menu_film_lookup(film_shadow, active, index);
}

static const struct FM_MenuStockExtension extension = {
    .enter = enter_film,
    .lookup = lookup_film,
};

static void install(void)
{
    FM_MenuStock_extend(&extension);
}
FM_ON(FM_BootSettings, install);

/* A catalog row that keeps its value list open (xpp_menu_property.h), for pages other than the
 * stock menu: the declaration's own keep_open, found through the labels the property reports. */
#include "xpp_menu_entries.h"
#include "xpp_menu_property.h"

int xpp_menu_property_keeps_open(unsigned int property, unsigned int index)
{
    extern const struct xpp_menu_item __x70_menu_items_start[];
    extern const struct xpp_menu_item __x70_menu_items_end[];
    const struct xpp_menu_item *item;
    const char *label = xpp_menu_property_label(property, index);
    unsigned int values = xpp_menu_property_values(property);
    if (!label || index >= values) return 0;
    for (item = __x70_menu_items_start; item < __x70_menu_items_end; ++item) {
        const struct xpp_menu_choices *catalog = item->dynamic_choices;
        if (!catalog || !catalog->keep_open || catalog->count(item) != values ||
            catalog->label(item, index) != label)
            continue;
        return catalog->keep_open(item, index) != 0;
    }
    return 0;
}

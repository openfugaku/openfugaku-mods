/* lib/menu: Static/dynamic catalogs; stock owns cursor movement and Apply. */
#include "internal.h"

unsigned int x70_menu_internal_choice_count(const struct x70_menu_item *item)
{
    unsigned int n = 0;
    if (item->dynamic_choices) return FM_LOG_CALL(item, item->dynamic_choices->count, Callback_Query, 0, 0, item->dynamic_choices->count(item));
    while (item->choices && n < MAX_CHOICES && item->choices[n].name) ++n;
    return n;
}

int x70_menu_internal_has_choices(const struct x70_menu_item *item)
{
    return item->choices || item->dynamic_choices;
}

/* Refresh only before stock enters the popup. An empty dynamic catalog is
 * valid data, but there is no selectable value to open. */
int x70_menu_internal_refresh_choices(const struct x70_menu_item *item)
{
    return x70_menu_internal_values_refresh(item) && x70_menu_internal_choice_count(item) != 0;
}

const char *x70_menu_internal_choice_name(const struct x70_menu_item *item, unsigned int index)
{
    if (item->dynamic_choices) return FM_LOG_CALL(item, item->dynamic_choices->label, Callback_Query, 0, 0, item->dynamic_choices->label(item, index));
    return item->choice_labels ? item->choice_labels[index] : item->choices[index].name;
}

int x70_menu_internal_choice_current(const struct x70_menu_item *item)
{
    unsigned int i, n = x70_menu_internal_choice_count(item);
    if (item->dynamic_choices) {
        int current = item->dynamic_choices->current ? FM_LOG_CALL(item, item->dynamic_choices->current, Callback_Query, 0, 0, item->dynamic_choices->current(item)) : -1;
        return current >= 0 && (unsigned int)current < n ? current : -1;
    }
    for (i = 0; item->value && i < n; ++i)
        if (READ(*item->value) == item->choices[i].value) return (int)i;
    return -1;
}

int x70_menu_internal_choice_allowed(const struct x70_menu_item *item, unsigned int index)
{
    return !item->dynamic_choices || !item->dynamic_choices->allowed ||
           FM_LOG_CALL(item, item->dynamic_choices->allowed, Callback_Query, 0, 0, item->dynamic_choices->allowed(item, index));
}

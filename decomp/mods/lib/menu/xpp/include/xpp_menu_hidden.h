/* Whether HIDE FEATURES (lib/features, linked weakly) or an entry's own rule hides it now. */
#ifndef XPP_MENU_HIDDEN_H
#define XPP_MENU_HIDDEN_H
#include "xpp_menu_entries.h"

int fm_feature_hidden(unsigned int key) __attribute__((weak));
static inline int xpp_menu_feature_hidden(unsigned int feature)
{
    return feature && fm_feature_hidden && fm_feature_hidden(feature);
}
static inline int xpp_menu_entry_hidden(const struct xpp_menu_entry *entry)
{
    return xpp_menu_feature_hidden(entry->feature) || (entry->hidden && entry->hidden());
}

/* menucom_request's answers for a row. Lists count a hidden row out and dim a disabled one. */
enum { XPP_MENU_ROW_ENABLED = 0, XPP_MENU_ROW_DISABLED = 2, XPP_MENU_ROW_HIDDEN = 3 };
/* An item's row: hidden with its feature or by its own rule; a heading, or a chooser with no choices now, is disabled. */
static inline unsigned int xpp_menu_item_row_state(int visible, int heading, int empty)
{
    return !visible ? XPP_MENU_ROW_HIDDEN : heading || empty ? XPP_MENU_ROW_DISABLED : XPP_MENU_ROW_ENABLED;
}
#endif

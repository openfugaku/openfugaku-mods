/* xpp_menu_entry_hidden (xpp_menu_hidden.h) for entries declared as mods declare them: this file is compiled as
 * a mod whose feature is FM_FEATURE_KEY. */
#include "xpp_menu_hidden.h"
#include <assert.h>

enum { OTHER_FEATURE = 7 };
static unsigned int hidden_feature;
static int own_rule;
int fm_feature_hidden(unsigned int key) { return key == hidden_feature; }
static int by_rule(void) { return own_rule; }

XPP_MENU_ENTRY(mods_row, .title = "ROW", .count = 2);
XPP_MENU_ENTRY(rule_row, .title = "RULE", .count = 2, .hidden = by_rule);
XPP_MENU_ENTRY_OF_FEATURE(others_row, OTHER_FEATURE, .title = "OTHER", .count = 2);
XPP_MENU_ENTRY_OF_FEATURE(free_row, 0, .title = "FREE", .count = 2);

static unsigned int hidden_rows(void)
{
    return (unsigned int)(xpp_menu_entry_hidden(&mods_row) | xpp_menu_entry_hidden(&rule_row) << 1 |
                          xpp_menu_entry_hidden(&others_row) << 2 | xpp_menu_entry_hidden(&free_row) << 3);
}

int main(void)
{
    assert(hidden_rows() == 0);
    hidden_feature = FM_FEATURE_KEY;
    assert(hidden_rows() == 3);
    hidden_feature = OTHER_FEATURE;
    assert(hidden_rows() == 4);
    hidden_feature = OTHER_FEATURE + 1;
    own_rule = 1;
    assert(hidden_rows() == 2);
    /* An item's row leaves the list when hidden, whatever else holds; it is only dimmed otherwise. */
    assert(xpp_menu_item_row_state(1, 0, 0) == XPP_MENU_ROW_ENABLED);
    assert(xpp_menu_item_row_state(1, 1, 0) == XPP_MENU_ROW_DISABLED);
    assert(xpp_menu_item_row_state(1, 0, 1) == XPP_MENU_ROW_DISABLED);
    assert(xpp_menu_item_row_state(0, 0, 0) == XPP_MENU_ROW_HIDDEN);
    assert(xpp_menu_item_row_state(0, 1, 1) == XPP_MENU_ROW_HIDDEN);
    return 0;
}

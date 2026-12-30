/* RIGHT, OK and LEFT on the BKT SETTING page, and its title.
 *
 * Stock's three key actions there open a row, or stay on the page after a row
 * closes, only for the page's own rows: they compare the table's property and
 * the row's key with a fixed list. A mod's row, and a row of a page it opens,
 * answers as the first of them, a row with a value list. */
#include "x70mod.h"
#include "fm_hook.h"
#include "xpp_menu_entries.h"

extern unsigned int menu_get_current_setting_id(void) __attribute__((long_call));
extern unsigned int menu_get_current_entry_value(void) __attribute__((long_call));
enum { BKT1_SETTING_PROPERTY = 636, VALUE_LIST_ROW = 0 };

static unsigned int page_property(void)
{
    return xpp_menu_cursor_item() ? BKT1_SETTING_PROPERTY : menu_get_current_setting_id();
}

static unsigned int page_row(void)
{
    return xpp_menu_cursor_item() ? VALUE_LIST_ROW : menu_get_current_entry_value();
}

extern char bkt_page_right_property_site[], bkt_page_right_row_site[];
extern char bkt_page_ok_property_site[], bkt_page_ok_row_site[];
extern char bkt_page_left_property_site[], bkt_page_left_row_site[];
FM_HOOK_BL_SITE(bkt_page_right_property_site, page_property);
FM_HOOK_BL_SITE(bkt_page_right_row_site, page_row);
FM_HOOK_BL_SITE(bkt_page_ok_property_site, page_property);
FM_HOOK_BL_SITE(bkt_page_ok_row_site, page_row);
FM_HOOK_BL_SITE(bkt_page_left_property_site, page_property);
FM_HOOK_BL_SITE(bkt_page_left_row_site, page_row);

/* The page's title stays behind an open list of one of its rows. Stock draws it
 * for the properties of its own lists; a mod's list counts as the page. A page
 * opened from this one has rows of its own, so the cursor is on an item there. */
struct open_table { unsigned int header[3]; const char *parent; };
extern const struct open_table *volatile menu_node[];
extern const char bkt1_setting_table[];
extern unsigned int menu_drawn_property(void) __attribute__((long_call));
static unsigned int title_property(void)
{
    const struct open_table *open = menu_node[0];
    return open && open->parent == bkt1_setting_table && !xpp_menu_cursor_item() ? BKT1_SETTING_PROPERTY : menu_drawn_property();
}
extern char bkt_page_title_property_site[];
FM_HOOK_BL_SITE(bkt_page_title_property_site, title_property);

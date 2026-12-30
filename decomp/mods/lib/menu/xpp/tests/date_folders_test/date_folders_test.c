/* Test mod for lib/menu's X-T20 engine: one DATE FOLDERS entry that also asks for a
 * row in SET UP > SAVE DATA SET-UP. The value is RAM only (the library's
 * staged preview applies every cursor move, MENU/OK keeps it, DISP/BACK
 * restores the value from the open). */
#include "xpp_menu_entries.h"

volatile unsigned int date_folders_test_value;

static unsigned int get(void)
{
    return date_folders_test_value;
}

static void set(unsigned int value)
{
    date_folders_test_value = value;
}

static const char *const values[] = { "OFF", "ON" };

XPP_MENU_ENTRY(date_folders_test, .title = "DATE FOLDERS", .count = 2, .values = values,
               .get = get, .set = set, .setup_list = XPP_MENU_SETUP_SAVE_DATA);

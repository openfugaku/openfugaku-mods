/* Test mod for the lib/settings menu gate on X-Processor Pro: one card-backed
 * entry (DATE FOLDERS, the save_data section's date_folders field) with a SET-UP
 * row and a Q slot. Like a real mod, set runs for every staged preview and
 * requests a save when the value changes; the tests check that the save waits
 * until the menu is closed and then holds the committed value. */
#include "x70mod.h"
#include "xpp_menu_entries.h"
#include "xpp_settings.h"
#include "../../../settings/generated/save_data.h"

volatile unsigned int menu_idle_test_value;
static char buffer[128];

static int decode(const char *text, int length)
{
    settings_save_data_t next;
    if (json_parse_settings_save_data_with_len(text, length, &next)) return -22;
    menu_idle_test_value = next.date_folders != 0;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    settings_save_data_t current;
    json_defaults_settings_save_data(&current);
    current.date_folders = menu_idle_test_value != 0;
    return json_emit_settings_save_data(&current, 0, writer);
}

X70_SHARED struct x70_settings_file menu_idle_test_settings =
    X70_SETTINGS_SECTION("save_data", decode, encode, buffer, sizeof buffer, 0);
XPP_SETTINGS_FILE(menu_idle_test_settings);

static unsigned int get(void)
{
    return menu_idle_test_value;
}

static void set(unsigned int value)
{
    if ((menu_idle_test_value != 0) == (value != 0)) return;
    menu_idle_test_value = value != 0;
    FM_NativeSettingsRequestSave(&menu_idle_test_settings, 0);
}

static const char *const values[] = { "OFF", "ON" };

XPP_MENU_ENTRY(menu_idle_test, .title = "DATE FOLDERS", .count = 2, .values = values,
               .get = get, .set = set, .setup_list = XPP_MENU_SETUP_SAVE_DATA);

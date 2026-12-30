/* Native X-Processor Pro menu adapter for MONOCHROMATIC COLOR.
 * The tone-effects XPP adapter owns the settings section and still pass; this
 * file publishes its two settings in the native I.Q., Fn and Q catalogs. */
#include "x70_menu.h"
#include "x70_settings.h"
#include "xpp_menu_entries.h"
#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#define MONO_COLOR_ICON .icon_resource = FM_STOCK_ICON(monochromatic_color),
#else
#define MONO_COLOR_ICON
#endif

extern struct xpp_menu_list ui_shooting_menu_node;
extern struct x70_settings_file tone_effects_settings;
extern volatile int tone_wc, tone_mg;
void tone_effects_menu_changed(int value);

#ifndef XPP_MONO_FILM_AFTER_KEY
#define XPP_MONO_FILM_AFTER_KEY XPP_FILM_SIMULATION_ROW_KEY
#endif
enum { TONE_KEY = 0x160 };

static const struct x70_setting_choice steps[] = {
    {"-9", -9}, {"-8", -8}, {"-7", -7}, {"-6", -6}, {"-5", -5}, {"-4", -4},
    {"-3", -3}, {"-2", -2}, {"-1", -1}, {"0", 0}, {"+1", 1}, {"+2", 2},
    {"+3", 3}, {"+4", 4}, {"+5", 5}, {"+6", 6}, {"+7", 7}, {"+8", 8}, {"+9", 9},
    {0, 0},
};
static const char *const step_labels[] = {
    "-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1", "0",
    "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9",
};

#define MONO_COLOR_ITEM(name, row_key, text, value_ptr) \
    X70_MENU_ITEM(name, VALUE) = { \
        .parent = &ui_shooting_menu_node, \
        .key = row_key, \
        .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_MONO_FILM_AFTER_KEY), \
        .label = text, \
        MONO_COLOR_ICON \
        .file = &tone_effects_settings, \
        .value = &value_ptr, \
        .choices = steps, \
        .choice_labels = step_labels, \
        .changed = tone_effects_menu_changed, \
    }

MONO_COLOR_ITEM(monochromatic_warm_cool_item, TONE_KEY + 7,
                "WARM / COOL (WC)", tone_wc);
MONO_COLOR_ITEM(monochromatic_magenta_green_item, TONE_KEY + 8,
                "MAGENTA / GREEN (MG)", tone_mg);

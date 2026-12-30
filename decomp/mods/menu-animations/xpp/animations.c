#include "fm_features.h"
#include "x70_menu.h"
#include "xpp_settings.h"
#include "../settings.h"

struct FM_FocalRoot;
extern const struct FM_FocalRoot *FM_XppFocal_root(void) __attribute__((weak));
extern const struct FM_FocalRoot *Focalized_root(void) __attribute__((weak));

/* The setting changes only the Focal page's motion: shown where a Focalized UI root that asks it
 * is linked (the X-T20's, or the X-Processor 4's). */
static int visible(const struct x70_menu_item *item)
{
    (void)item;
    return FM_XppFocal_root != 0 || Focalized_root != 0;
}

static const struct x70_setting_choice choices[] = {
    {"off", 0}, {"on", 1}, {0, 0},
};
static const char *const labels[] = {"OFF", "ON"};

XPP_SETTINGS_FILE(animation_settings);
X70_MENU_ITEM(menu_animations_item, VALUE) = {
    .parent = &xpp_menu_screen_node, .key = 0x114, .label = "MENU ANIMATIONS",
    .visible = visible,
    .file = &animation_settings, .value = &menu_animations_enabled,
    .choices = choices, .choice_labels = labels, .set_up_reset = 1,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
FM_FEATURE("MENU ANIMATIONS");

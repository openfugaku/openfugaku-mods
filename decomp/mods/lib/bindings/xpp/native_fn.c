/* Stock's FUNCTION (Fn) SETTING beside the bindings. A button's native Fn
 * assignment and its binding are two owners of one press; assigning Fn gives
 * the button back to stock. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "fujimod_binding_actions.h"
#include "fujimod_bindings.h"
#include "bindings_catalog.h"
#include <actions.generated.h>

#if defined(FM_XT20_STOCK_MENU) || defined(XPP_CONTROLS_XE3)
static void give_back(int control)
{
    fujimod_binding_set(control, FUJIMOD_BINDING_STOCK);
    FM_NativeSettingsRequestSave(&fujimod_bindings_settings, 0);
}
#endif

#ifdef FM_XT20_STOCK_MENU
static void press_color(const struct x70_menu_item *item)
{
    bindings_action_step((int)item->context, 1);
}

/* The native Fn list already has settings for dynamic range and self-timer.
 * Keep those native routes and add COLOR alongside D RANGE. */
enum { FN_KEY_DYNAMIC_RANGE = 9, FN_SETTING_KEY = 0xf0 };
XPP_MENU_ICON_TEXT(bindings_drange_label, "D RANGE", XPP_ASSIGN_D_RANGE_ICON);
XPP_MENU_TEXT(bindings_fn_setting_label, "FUNCTION (Fn) SETTING");
X70_MENU_ITEM(bindings_fn_color, COMMAND) = {
    .label = "COLOR", .context = FUJIMOD_BINDING_STILLCOLOR,
    .icon_resource = XPP_ASSIGN_COLOR_ICON,
    .fn_action = press_color, .fn_action_identity = X70_ACTION_STILLCOLOR,
    .fn_after_key = XPP_MENU_FN_AFTER_KEY(FN_KEY_DYNAMIC_RANGE),
};

unsigned int xpp_menu_stock_fn_label(int picker, unsigned int key)
{
    if (picker && key == FN_KEY_DYNAMIC_RANGE) return XPP_MENU_TEXT_WORD(bindings_drange_label);
    if (!picker && key == FN_SETTING_KEY) return XPP_MENU_TEXT_WORD(bindings_fn_setting_label);
    return 0;
}

void xpp_menu_stock_fn_committed(unsigned int slot)
{
    /* Native FUNC1..7 follow stock's input conversion table. A deliberate
     * Fn assignment supersedes its button's older controls.dial override. */
    static const unsigned char controls[] = {
        FUJIMOD_CONTROL_FN1_BUTTON, FUJIMOD_CONTROL_SELECTOR_UP_BUTTON,
        FUJIMOD_CONTROL_SELECTOR_LEFT_BUTTON, FUJIMOD_CONTROL_SELECTOR_RIGHT_BUTTON,
        FUJIMOD_CONTROL_SELECTOR_DOWN_BUTTON, FUJIMOD_CONTROL_AE_LOCK_BUTTON,
        FUJIMOD_CONTROL_AF_LOCK_BUTTON,
    };
    if (slot < sizeof controls) give_back(controls[slot]);
}
#elif defined(XPP_CONTROLS_XE3)
void xpp_menu_stock_fn_committed(unsigned int slot)
{
    /* Native Function Setting slots follow the event table at 0x00eae0f4. */
    switch (slot) {
    case 0: give_back(FUJIMOD_CONTROL_FN1_BUTTON); break;
    case 5: give_back(FUJIMOD_CONTROL_AE_LOCK_BUTTON); break;
    case 6: give_back(FUJIMOD_CONTROL_AF_LOCK_BUTTON); break;
    case 7: give_back(FUJIMOD_CONTROL_COMMAND_CONTROL_PRESS); break;
    default: break; /* Touch Fn slots have no Controls binding. */
    }
}
#endif

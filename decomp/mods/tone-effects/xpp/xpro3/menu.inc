/* TONE EFFECTS' menu on the X-Pro3 2.00 (xpro3-200-xp4), included by ../tone_effects.c in place of its FILM EFFECTS
 * rows (the target header sets XPP_TONE_MENU_FILE): one value row straight on the I.Q. list, HIGHLIGHT ROLLOFF
 * (OFF / WEAK / STRONG), key 0x150, before HALATION's rows (0x152..). VIGNETTE, SPLIT TONING and MONOCHROMATIC COLOR
 * keep their settings keys but have no rows here (OFF unless SETTINGS.JSN sets them).
 *
 * The X-Pro3 Q tile draws a mod value only as an icon, and the Fn list shows IMAGE SIZE's badge for a row without
 * one. The tiles and the badge are weak references (xpro3_q_rolloff_<n>_icon, xpro3_fn_rolloff_icon): an icon
 * generator linked into the card supplies them; without one the Q tile stays gray. */

static const char *const rolloff_labels[3] = {"OFF", "WEAK", "STRONG"};

/* A choice (UI task, once per change). */
void tone_effects_menu_changed(int value)
{
    (void)value;
    FM_LiveViewLookChanged_emit();
}

static unsigned int rolloff_count(const struct xpp_menu_item *item) { (void)item; return 3; }
static const char *rolloff_label(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    return index < 3 ? rolloff_labels[index] : "";
}
static int rolloff_current(const struct xpp_menu_item *item) { (void)item; return tone_rolloff; }
/* Before the card's section is read a choice would be overwritten by it. */
static int rolloff_allowed(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    return x70_settings_loaded(&tone_effects_settings) && index < 3;
}
static void rolloff_apply(const struct xpp_menu_item *item, unsigned int index)
{
    if (!rolloff_allowed(item, index) || (int)index == tone_rolloff)
        return;
    tone_rolloff = (int)index;
    FM_LiveViewLookChanged_emit();
    FM_NativeSettingsRequestSave(&tone_effects_settings, 0);
}
static const struct xpp_menu_choices rolloff_choices = {rolloff_count, rolloff_label, rolloff_current, rolloff_apply,
                                                        rolloff_allowed};

extern char xpro3_q_rolloff_0_icon__xpp_icon_id[] __attribute__((weak));
extern char xpro3_q_rolloff_1_icon__xpp_icon_id[] __attribute__((weak));
extern char xpro3_q_rolloff_2_icon__xpp_icon_id[] __attribute__((weak));
extern char xpro3_fn_rolloff_icon__xpp_icon_id[] __attribute__((weak));
static const unsigned int rolloff_quick_icons[3] = {(unsigned int)xpro3_q_rolloff_0_icon__xpp_icon_id,
                                                    (unsigned int)xpro3_q_rolloff_1_icon__xpp_icon_id,
                                                    (unsigned int)xpro3_q_rolloff_2_icon__xpp_icon_id};
X70_MENU_ITEM(tone_rolloff_item, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = 0x150, .label = "HIGHLIGHT ROLLOFF",
    .dynamic_choices = &rolloff_choices, .choice_capacity = 3, .quick_icons = rolloff_quick_icons,
    .icon_resource = (unsigned int)xpro3_fn_rolloff_icon__xpp_icon_id,
};

/* C1-C7 keep HIGHLIGHT ROLLOFF beside stock's record (lib/custom-setting-extras; a slot saved before recalls OFF). */
#include "fm_custom_extra.h"
static int rolloff_extra_get(void) { return tone_rolloff; }
static void rolloff_extra_set(int value)
{
    if (value < 0 || value >= 3 || value == tone_rolloff)
        return;
    tone_rolloff = value;
    FM_LiveViewLookChanged_emit();
    if (x70_settings_loaded(&tone_effects_settings))
        FM_NativeSettingsRequestSave(&tone_effects_settings, 0);
}
static const struct FM_CustomExtra rolloff_extra = {"highlight_rolloff", 0, rolloff_extra_get, rolloff_extra_set};
FM_CUSTOM_EXTRA_ENROLL(rolloff_extra);

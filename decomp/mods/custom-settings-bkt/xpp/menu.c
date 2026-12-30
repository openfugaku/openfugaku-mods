/* The BKT SELECT row (lib/drive-modes) and the slot rows of the BKT SETTING page. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "xpp_settings.h"
#include "fm_event.h"
#include "xpp_menu_entries.h"
#include "custom_settings_bkt.h"
#include "slot_choices.h"

#ifdef XPP_BKT_CHOICE_ROW

/* CUSTOM SETTINGS BKT as rows of the stock SHOOTING SETTING list, after FILM SIMULATION BKT, on a
 * body whose stock BKT list the mod does not extend (X-S10 3.11: BKT is a popup of the DRIVE
 * setting; NOTES.md, X-S10 3.11). The bracket stays stock's drive choice, DRIVE > BKT > FILM
 * SIMULATION BKT; these rows say what its three frames develop with:
 *
 *   CUSTOM SETTINGS BKT  OFF: stock's three films. ON: the shot's own settings, then frames 2, 3.
 *   CUSTOM BKT FRAME 2   ---, C1..CN
 *   CUSTOM BKT FRAME 3   ---, C1..CN
 *
 * The rows are lib/menu's XPP_MENU_SETUP_SHOOTING items, which take values only (no page). */
#ifndef XPP_BKT_FILM_ROW_KEY
#error "custom-settings-bkt: the target names the SHOOTING SETTING list's FILM SIMULATION BKT row"
#endif

enum { KEY_CHOICE = 0x0b, KEY_FRAME2 = 0x0c, KEY_FRAME3 = 0x0d };

int FM_customSettingsBkt_captureEnabled(void)
{
    return FM_customSettingsBkt.on != 0;
}

static unsigned int choice_count(const struct xpp_menu_item *item)
{
    (void)item;
    return 2;
}

static const char *choice_label(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    return index == 1 ? "ON" : index == 0 ? "OFF" : "";
}

static int choice_current(const struct xpp_menu_item *item)
{
    (void)item;
    return FM_customSettingsBkt.on != 0;
}

static void choice_apply(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    if (index > 1 || FM_customSettingsBkt.on == index) return;
    FM_customSettingsBkt.on = (unsigned char)index;
    FM_customSettingsBkt_changed();
    save();
}

static const struct xpp_menu_choices choice_choices = {
    .count = choice_count, .label = choice_label, .current = choice_current, .apply = choice_apply,
};

X70_MENU_ITEM(csbkt_choice_row, VALUE) = {
    .parent = &xpp_menu_shooting_node, .key = KEY_CHOICE, .label = "CUSTOM SETTINGS BKT",
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_BKT_FILM_ROW_KEY),
    .dynamic_choices = &choice_choices, .choice_capacity = 2,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
X70_MENU_ITEM(csbkt_frame2_row, VALUE) = {
    .parent = &xpp_menu_shooting_node, .key = KEY_FRAME2, .label = "CUSTOM BKT FRAME 2",
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_BKT_FILM_ROW_KEY),
    .dynamic_choices = &slot2_choices, .choice_capacity = SLOT_CHOICES,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
X70_MENU_ITEM(csbkt_frame3_row, VALUE) = {
    .parent = &xpp_menu_shooting_node, .key = KEY_FRAME3, .label = "CUSTOM BKT FRAME 3",
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_BKT_FILM_ROW_KEY),
    .dynamic_choices = &slot3_choices, .choice_capacity = SLOT_CHOICES,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};

#else
#include "xpp_menu_lists.h"
#include "fm_bkt_modes.h"
#ifndef XPP_BKT_SELECT_BADGE_WORD
#define XPP_BKT_SELECT_BADGE_WORD 1
#endif

#if XPP_BKT_SELECT_BADGE_WORD >= 0
#include "xpp_icons.h"
#include "fm_setting_bracket_badge.h"
/* The BKT SELECT row's badge: the drive item's [C] plate on the stock BKT badges'
 * canvas (lib/setting-bracket/badge). The record's badge word takes the 150x42 stock canvas,
 * as the stock rows keep theirs there; Focal's row column takes the same ink
 * cropped to the cell (52x42), as its own lists draw a row icon at the badge's size. */
XPP_ICON(custom_settings_bkt_badge, 150, 42, FM_SettingBracket_badge);
XPP_ICON(custom_settings_bkt_badge_cell, 52, 42, FM_SettingBracket_badgeCell);
#endif

enum {
    KEY_CUSTOM1 = 0x0b,
    KEY_CUSTOM2 = 0x0c,
    KEY_CUSTOM3 = 0x0d,
    KEY_CUSTOM4 = 0x0e,
    KEY_CUSTOM5 = 0x0f,
    KEY_CUSTOM6 = 0x10,
    KEY_GROUPED_NAMES = 0x11,
};

#if XPP_BKT_SELECT_BADGE_WORD >= 0
/* BKT SELECT is a stock value list, so the row's leading artwork comes from its
 * caption word: an XPP_MENU_ICON_TEXT declaration is both the caption stock
 * draws and the icon Focal's list draws in the column (xpp_menu_row_icon). */
static XPP_MENU_ICON_TEXT(select_label, "CUSTOM SETTINGS BKT",
                          XPP_ICON_WORD(custom_settings_bkt_badge_cell));
#define SELECT_TEXT &select_label.label
#define SELECT_BADGE XPP_ICON_WORD(custom_settings_bkt_badge)
#define SELECT_PAGE_ICON XPP_ICON_WORD(custom_settings_bkt_badge_cell)
#else
static XPP_MENU_TEXT(select_label, "CUSTOM SETTINGS BKT");
#define SELECT_TEXT &select_label
#define SELECT_BADGE 0
#define SELECT_PAGE_ICON 0
#endif

/* The stock FILM SIMULATION BKT is the carrier: it stays in the camera's own settings. */
static const struct FM_BktMode mode = {
    .name = "custom_settings", .text = SELECT_TEXT, .badge = SELECT_BADGE,
    .like = XPP_BKT_FILM_CHOICE, .after_like = 1, .changed = FM_customSettingsBkt_changed,
};

static void register_mode(void)
{
    (void)FM_BktMode_register(&mode);
}
FM_ON(FM_BktModesCollect, register_mode);

int FM_customSettingsBkt_captureEnabled(void)
{
    return FM_BktMode_active(&mode);
}

static unsigned int current_count(const struct xpp_menu_item *item)
{
    (void)item;
    return 1;
}

static const char *current_label(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    return index ? "" : "CURRENT";
}

static int current_current(const struct xpp_menu_item *item)
{
    (void)item;
    return 0;
}

static void current_apply(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    (void)index;
}

static const struct xpp_menu_choices current_choices = {
    .count = current_count, .label = current_label, .current = current_current,
    .apply = current_apply,
};

#ifdef XPP_BKT_HAS_GROUPED_NAMES
static unsigned int grouped_count(const struct xpp_menu_item *item)
{
    (void)item;
    return 2;
}

static const char *grouped_label(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    return index == 1 ? "ON" : "OFF";
}

static int grouped_current(const struct xpp_menu_item *item)
{
    (void)item;
    return FM_customSettingsBkt.grouped_filenames ? 1 : 0;
}

static void grouped_apply(const struct xpp_menu_item *item, unsigned int index)
{
    unsigned char on = index == 1 ? 1 : 0;
    (void)item;
    if (FM_customSettingsBkt.grouped_filenames == on) return;
    FM_customSettingsBkt.grouped_filenames = on;
    FM_customSettingsBkt_changed();
    save();
}

static const struct xpp_menu_choices grouped_choices = {
    .count = grouped_count, .label = grouped_label,
    .current = grouped_current, .apply = grouped_apply,
};
#endif

static const struct xpp_menu_page custom_bkt_page = {.title = "CUSTOM SETTINGS BKT"};
X70_MENU_ITEM(csbkt_page_item, PAGE) = {
    .label = "CUSTOM SETTINGS BKT", .page = &custom_bkt_page,
};
X70_MENU_ITEM(csbkt_page_opener, PAGE) = {
    .parent = &xpp_menu_bkt_node, .key = KEY_CUSTOM1, .label = "CUSTOM SETTINGS BKT",
    .open_page = &csbkt_page_item, .icon_resource = SELECT_PAGE_ICON,
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_BKT_FILM_ROW_KEY),
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};

X70_MENU_ITEM(csbkt_current_item, VALUE) = {
    .parent_item = &csbkt_page_item, .key = KEY_CUSTOM1, .label = "CUSTOM 1",
    .dynamic_choices = &current_choices, .choice_capacity = 1,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
X70_MENU_ITEM(csbkt_slot2_item, VALUE) = {
    .parent_item = &csbkt_page_item, .key = KEY_CUSTOM2, .label = "CUSTOM 2",
    .dynamic_choices = &slot2_choices, .choice_capacity = SLOT_CHOICES,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
X70_MENU_ITEM(csbkt_slot3_item, VALUE) = {
    .parent_item = &csbkt_page_item, .key = KEY_CUSTOM3, .label = "CUSTOM 3",
    .dynamic_choices = &slot3_choices, .choice_capacity = SLOT_CHOICES,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#if XPP_BKT_MAX_LATER >= 3
X70_MENU_ITEM(csbkt_slot4_item, VALUE) = {
    .parent_item = &csbkt_page_item, .key = KEY_CUSTOM4, .label = "CUSTOM 4",
    .dynamic_choices = &slot4_choices, .choice_capacity = SLOT_CHOICES,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#endif
#if XPP_BKT_MAX_LATER >= 4
X70_MENU_ITEM(csbkt_slot5_item, VALUE) = {
    .parent_item = &csbkt_page_item, .key = KEY_CUSTOM5, .label = "CUSTOM 5",
    .dynamic_choices = &slot5_choices, .choice_capacity = SLOT_CHOICES,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#endif
#if XPP_BKT_MAX_LATER >= 5
X70_MENU_ITEM(csbkt_slot6_item, VALUE) = {
    .parent_item = &csbkt_page_item, .key = KEY_CUSTOM6, .label = "CUSTOM 6",
    .dynamic_choices = &slot6_choices, .choice_capacity = SLOT_CHOICES,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#endif
#ifdef XPP_BKT_HAS_GROUPED_NAMES
X70_MENU_ITEM(csbkt_grouped_names_item, VALUE) = {
    .parent_item = &csbkt_page_item, .key = KEY_GROUPED_NAMES, .label = "GROUPED FILENAMES",
    .dynamic_choices = &grouped_choices, .choice_capacity = 2,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#endif

#endif

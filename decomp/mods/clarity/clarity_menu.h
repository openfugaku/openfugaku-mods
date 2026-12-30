#ifndef FM_CLARITY_MENU_H
#define FM_CLARITY_MENU_H

/* Native placements and choice adapters. CLARITY supplies the callbacks
 * and value accessors before including this header. */
#include "x70_clarity.h"

#if defined(XPP_TARGET) || defined(XP4_TARGET)

#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "fm_a7_menu_projection.h"

#if defined(FM_XT20_STOCK_MENU)
#include "xpp_stock_feel_icons.h"

static unsigned int FM_ClarityMenuCount(const struct xpp_menu_item *item)
{
    (void)item;
    return 11;
}

static const char *FM_ClarityMenuLabel(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    return index < 11 ? clarity_labels[index] : "";
}

static int FM_ClarityMenuCurrent(const struct xpp_menu_item *item)
{
    (void)item;
    return X70_CLARITY_MAX - FM_ClarityValue();
}

static int FM_ClarityMenuAllowed(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    return index < 11 && FM_ClaritySettingsLoaded();
}

static void FM_ClarityMenuApply(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    if (index < 11)
        FM_ClaritySet(X70_CLARITY_MAX - (int)index, 1);
}

static unsigned int clarity_menu_checkpoint;

static void FM_ClarityMenuCheckpoint(const struct xpp_menu_item *item)
{
    (void)item;
    clarity_menu_checkpoint = clarity_custom_snapshot();
}

static void FM_ClarityMenuRestore(const struct xpp_menu_item *item)
{
    (void)item;
    clarity_custom_restore(clarity_menu_checkpoint);
}

static const struct xpp_menu_choices clarity_menu_choices = {
    .count = FM_ClarityMenuCount,
    .label = FM_ClarityMenuLabel,
    .current = FM_ClarityMenuCurrent,
    .apply = FM_ClarityMenuApply,
    .allowed = FM_ClarityMenuAllowed,
    .checkpoint = FM_ClarityMenuCheckpoint,
    .restore = FM_ClarityMenuRestore,
};

extern struct xpp_menu_list ui_shooting_menu_node;
#define FM_CLARITY_NATIVE_MENU_DECLARATIONS() \
    X70_MENU_ITEM(clarity_item, VALUE) = { \
        FM_A7_ITEM_OCCURRENCE(clarity_item), .key = 0x148, .label = "CLARITY", \
        .dynamic_choices = &clarity_menu_choices, .choice_capacity = 11, \
        .icon_resource = FM_STOCK_ICON(clarity), \
    }

#elif defined(XPP_MENU_IQ_PAGES)

static const char *const FM_ClarityStateLabels[] = {"OFF", "ON"};
static const char *const FM_ClarityStrengthLabels[] = {"-5", "-4", "-3", "-2", "-1", "+1", "+2", "+3", "+4", "+5"};

static unsigned int FM_ClarityPageCount(const struct xpp_menu_item *item)
{
    return item->key == 0x149 ? 10u : 2u;
}

static const char *FM_ClarityPageLabel(const struct xpp_menu_item *item, unsigned int index)
{
    if (item->key == 0x149)
        return index < 10 ? FM_ClarityStrengthLabels[index] : "";
    return index < 2 ? FM_ClarityStateLabels[index] : "";
}

static int FM_ClarityPageCurrent(const struct xpp_menu_item *item)
{
    if (item->key == 0x149) {
        int strength = FM_ClarityStrength();
        return strength < 0 ? strength + 5 : strength > 0 ? strength + 4 : 5;
    }
    return FM_ClarityValue() != 0;
}

static int FM_ClarityPageAllowed(const struct xpp_menu_item *item, unsigned int index)
{
    return index < FM_ClarityPageCount(item) && FM_ClaritySettingsLoaded();
}

static void FM_ClarityPageApply(const struct xpp_menu_item *item, unsigned int index)
{
    if (!FM_ClarityPageAllowed(item, index))
        return;
    if (item->key == 0x149) {
        int strength = index < 5 ? (int)index - 5 : (int)index - 4;
        FM_ClaritySetStrength(strength, 1);
    } else {
        FM_ClaritySet(index != 0 ? FM_ClarityStrength() : 0, 1);
    }
}

static const struct xpp_menu_choices clarity_page_choices = {
    .count = FM_ClarityPageCount,
    .label = FM_ClarityPageLabel,
    .current = FM_ClarityPageCurrent,
    .apply = FM_ClarityPageApply,
    .allowed = FM_ClarityPageAllowed,
};

extern struct xpp_menu_list ui_shooting_menu_node;
#define FM_CLARITY_NATIVE_MENU_DECLARATIONS() \
    X70_MENU_ITEM(clarity_state_item, VALUE) = { \
        FM_A7_ITEM_OCCURRENCE(clarity_state_item), .key = 0x148, .label = "CLARITY", \
        .dynamic_choices = &clarity_page_choices, .choice_capacity = 2, \
    }; \
    X70_MENU_ITEM(clarity_strength_item, VALUE) = { \
        FM_A7_ITEM_OCCURRENCE(clarity_strength_item), .key = 0x149, .label = "STRENGTH", \
        .dynamic_choices = &clarity_page_choices, .choice_capacity = 10, \
    }

#elif defined(XP4_TARGET)

static unsigned int FM_ClarityXp4Current(void)
{
    return (unsigned int)(X70_CLARITY_MAX - FM_ClarityValue());
}

static void FM_ClarityXp4Apply(unsigned int index)
{
    if (index < 11 && FM_ClaritySettingsLoaded())
        FM_ClaritySet(X70_CLARITY_MAX - (int)index, 1);
}

#define FM_CLARITY_NATIVE_MENU_DECLARATIONS() \
    XPP_MENU_ENTRY(clarity_entry, .title = "CLARITY", .count = 11, .values = clarity_labels, \
                   .get = FM_ClarityXp4Current, .set = FM_ClarityXp4Apply, \
                   FM_A7_ENTRY_OCCURRENCE(clarity_entry), \
                   FM_A7_BANK_OCCURRENCE(clarity_entry))

#else

static const char *const FM_ClarityNativeValues[] = {
    "OFF", "-5", "-4", "-3", "-2", "-1", "+1", "+2", "+3", "+4", "+5",
};

static unsigned int FM_ClarityNativeCurrent(void)
{
    int value = FM_ClarityValue();
    if (!value)
        return 0;
    return value < 0 ? (unsigned int)(value + 6) : (unsigned int)(value + 5);
}

static void FM_ClarityNativeApply(unsigned int index)
{
    if (index <= 10 && FM_ClaritySettingsLoaded())
        FM_ClaritySet(index == 0 ? 0 : index <= 5 ? (int)index - 6 : (int)index - 5, 1);
}

#define FM_CLARITY_NATIVE_MENU_DECLARATIONS() \
    XPP_MENU_ENTRY(clarity_entry, .title = "CLARITY", .count = 11, .values = FM_ClarityNativeValues, \
                   .get = FM_ClarityNativeCurrent, .set = FM_ClarityNativeApply, \
                   .setup_list = XPP_MENU_SETUP_IMAGE, \
                   .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(0x31), \
                   .custom_save_after_key = XPP_MENU_SETUP_AFTER_KEY(0x0d))

#endif

#if defined(FM_XT20_STOCK_MENU) && defined(XPP_STILL_RAW_CONVERSION) && defined(XPP_MAKERNOTE_NATIVE_ABI)
static const char *const FM_ClarityRawLabels[] = {
    "OFF", "-5", "-4", "-3", "-2", "-1", "+1", "+2", "+3", "+4", "+5",
};

static unsigned int FM_ClarityRawMenuCurrent(void)
{
    int value = FM_ClarityRawCurrent();
    return value == 0 ? 0u : value < 0 ? (unsigned int)(value + 6) : (unsigned int)(value + 5);
}

static void FM_ClarityRawMenuApply(unsigned int index)
{
    if (index <= 10)
        FM_ClarityRawApply(index == 0 ? 0 : index <= 5 ? (int)index - 6 : (int)index - 5, 1);
}

#if defined(FM_DECLARATIONS_READ) || defined(FM_A7_RECORD_clarity_raw)
#define FM_CLARITY_NATIVE_RAW_MENU() \
    XPP_MENU_ENTRY(raw_clarity_entry, .title = "CLARITY", .count = 11, .values = FM_ClarityRawLabels, \
                   .get = FM_ClarityRawMenuCurrent, .set = FM_ClarityRawMenuApply, \
                   FM_A7_ENTRY_OCCURRENCE(raw_clarity_entry), \
                   .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q)
#endif
#endif
#ifndef FM_CLARITY_NATIVE_RAW_MENU
#define FM_CLARITY_NATIVE_RAW_MENU()
#endif

#define FM_CLARITY_NATIVE_MENU() \
    FM_CLARITY_NATIVE_MENU_DECLARATIONS(); \
    FM_CLARITY_NATIVE_RAW_MENU()

#else

#include "x70_menu.h"

extern const struct x70_menu_item clarity_item, clarity_raw_item;

static void FM_ClarityMenuChanged(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&clarity_item);
}

static void FM_ClarityRawMenuChanged(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&clarity_raw_item);
}

#endif

#endif

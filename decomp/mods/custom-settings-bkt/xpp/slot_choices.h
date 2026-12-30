/* The choices of a later frame's row (--- or one of the body's C1..CN) and the save request, for the
 * two menu forms: the BKT SETTING page and the SHOOTING SETTING rows (menu.c). */
#ifndef FM_CUSTOM_SETTINGS_BKT_SLOT_CHOICES_H
#define FM_CUSTOM_SETTINGS_BKT_SLOT_CHOICES_H

#include "x70_menu.h"
#include "x70_settings.h"
#include "custom_settings_bkt.h"

enum { SLOT_CHOICES = FM_BKT_SAVED_SLOTS + 1 };

static void save(void)
{
    FM_NativeSettingsRequestSave(&FM_customSettingsBkt_settings, 0);
}

static unsigned int slot_count(const struct xpp_menu_item *item)
{
    (void)item;
    return SLOT_CHOICES;
}

static const char *slot_label(const struct xpp_menu_item *item, unsigned int index)
{
    static const char *const labels[] = {"---", "C1", "C2", "C3", "C4", "C5", "C6", "C7"};
    (void)item;
    return index < SLOT_CHOICES ? labels[index] : "";
}

static void slot_set(unsigned char *slot, unsigned int index)
{
    if (index >= SLOT_CHOICES || *slot == index) return;
    *slot = (unsigned char)index;
    FM_customSettingsBkt_changed();
    save();
}

#define DEFINE_SLOT_CHOICES(num, idx) \
    static int slot##num##_current(const struct xpp_menu_item *item) \
    { \
        (void)item; \
        return FM_customSettingsBkt.slots[(idx)]; \
    } \
    static void slot##num##_apply(const struct xpp_menu_item *item, unsigned int index) \
    { \
        (void)item; \
        slot_set(&FM_customSettingsBkt.slots[(idx)], index); \
    } \
    static const struct xpp_menu_choices slot##num##_choices = { \
        .count = slot_count, .label = slot_label, \
        .current = slot##num##_current, .apply = slot##num##_apply, \
    }

DEFINE_SLOT_CHOICES(2, 0);
DEFINE_SLOT_CHOICES(3, 1);
#if XPP_BKT_MAX_LATER >= 3
DEFINE_SLOT_CHOICES(4, 2);
#endif
#if XPP_BKT_MAX_LATER >= 4
DEFINE_SLOT_CHOICES(5, 3);
#endif
#if XPP_BKT_MAX_LATER >= 5
DEFINE_SLOT_CHOICES(6, 4);
#endif

#endif

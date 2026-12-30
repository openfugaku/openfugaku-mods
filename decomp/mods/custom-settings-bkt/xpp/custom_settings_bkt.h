/* CUSTOM SETTINGS BKT on the X-Processor Pro and X-Processor 4: the drive-time setting and
 * the per-development field override (README.md, research notes in NOTES.md). */
#ifndef FM_CUSTOM_SETTINGS_BKT_H
#define FM_CUSTOM_SETTINGS_BKT_H

#include "fm_development_bracket.h"

/* Stored in FUJIMOD/SETTINGS.JSN section "custom_settings_bkt":
 *   slots[0..FM_BKT_LATER_SLOTS-1] (JSON keys "slot2".."slot6") hold 0 for empty (---)
 *   and 1..FM_BKT_SAVED_SLOTS for the body's stock C1..CN records.
 *   grouped_filenames (when XPP_BKT_HAS_GROUPED_NAMES is defined) is 0 (OFF) by default.
 *   on (JSON key "on", when XPP_BKT_CHOICE_ROW is defined) is the mod's own OFF/ON row, on a body
 *   whose BKT list takes no added choice; 0 (OFF) by default. */
#ifndef XPP_BKT_CUSTOM_SLOTS
#define XPP_BKT_CUSTOM_SLOTS 7u
#endif
#ifndef XPP_BKT_MAX_LATER
#define XPP_BKT_MAX_LATER 2u
#endif
enum {
    FM_BKT_SAVED_SLOTS = XPP_BKT_CUSTOM_SLOTS,
    FM_BKT_LATER_SLOTS = XPP_BKT_MAX_LATER,
};

struct FM_CustomSettingsBkt {
    unsigned char slots[FM_BKT_LATER_SLOTS];
    unsigned char grouped_filenames;
#ifdef XPP_BKT_CHOICE_ROW
    unsigned char on;
#endif
};
extern struct FM_CustomSettingsBkt FM_customSettingsBkt;

struct x70_settings_file;
extern struct x70_settings_file FM_customSettingsBkt_settings;

int FM_customSettingsBkt_captureEnabled(void);
/* The choice or a slot changed: the new plan goes to the camera (settings.c). */
void FM_customSettingsBkt_changed(void);
/* The white balance shift saved with a custom setting, 0..FM_BKT_SAVED_SLOTS-1. */
struct FM_BracketShift FM_customSettingsBkt_savedShift(unsigned int custom);

#endif

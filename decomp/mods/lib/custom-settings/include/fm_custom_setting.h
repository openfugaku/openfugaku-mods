/* Settings a mod owns that CUSTOM SETTINGS carries (DESIGN.md). The file
 * vocabulary and the SETTING CONTROL rows are generated from
 * lib/settings/schemas/recipe.schema.json; the owning mod registers how to
 * read and set the live values. */
#ifndef FM_CUSTOM_SETTING_H
#define FM_CUSTOM_SETTING_H
#include <target/fm_custom_setting_ids.h>
#include "../../../include/fm_bits.h"

#define FM_CUSTOM_WIDE_STORAGE 128u
#define FM_CUSTOM_RATIO_TEXT 16

/* Dynamically listed choices whose stored form is independent of their position. */
struct FM_CustomChoices {
    int (*count)(void);
    int (*stored)(int position);
    int (*position)(int stored);
    void (*text)(int stored, char *out);
};

/* How a review dialog names one value. */
struct FM_CustomValue {
    const char *label;          /* "HALATION STRENGTH" */
    const char *short_label;    /* "HALATION" */
    /* One text per stored value, from the value's minimum up. Null shows the
     * signed number. */
    const char *const *texts;
    /* The menu row that shows this value (the menu library's item), so a
     * menu can mark the rows custom settings control. */
    const void *row;
    /* The declared action that edits this value, as FM_Action_name returns
     * it. A value editor can find this value from its menu node. */
    const char *action;
};

/* One enrolled setting's owner. Values are in the generated table's form and
 * order (fm_custom_setting_formats[id].first onward): an enum as its
 * zero-based index in schema order, an integer as itself. */
struct FM_CustomSetting {
    const struct FM_CustomValue *values;    /* one per carried value */
    /* The live values. 0 when the live state has no carried form (GRAIN
     * EFFECT's AUTO); values are then the defaults. */
    int (*current)(int *values);
    /* Set the live values. persist nonzero saves the owner's section;
     * zero is a preview. Callers pass values inside the schema's range. */
    void (*apply)(const int *values, int persist);
    /* Optional, for an owner that holds stock settings while it is on (D
     * RANGE PRIORITY holds DYNAMIC RANGE and the tones): let go of them. A
     * recall calls this before it sets the stock settings and apply after,
     * so the owner takes the recalled stock values as its starting point.
     * Such an owner is not an effect on a developed frame: a development
     * (FM_CUSTOM_DEVELOPMENT) leaves it alone. */
    void (*release)(void);
    /* Optional: rewrite values that mean the same to one form before they
     * are compared or saved (GRAIN EFFECT OFF has no size). */
    void (*canonical)(int *values);
    /* Optional pair: the complete live state for a preview's restore, when
     * it holds more than the carried values. */
    unsigned int (*snapshot)(void);
    void (*restore)(unsigned int snapshot);
    /* Optional picker for this setting's exact width:height value. */
    const struct FM_CustomChoices *ratio_choices;
};
/* The owning mod defines its setting once, by the id in the schema:
 *     FM_CUSTOM_SETTING(halation) = {.values = ..., .current = ..., .apply = ...};
 * An id the schema does not list does not compile. The setting is enrolled
 * whenever the mod is linked: there is no registration call. */
#ifdef FM_FEATURE_KEY
#define FM_CUSTOM_SETTING_FEATURE FM_FEATURE_KEY
#else
#define FM_CUSTOM_SETTING_FEATURE 0u
#endif
/* The owning mod's feature (lib/features): while it is hidden the setting
 * has no owner. */
#define FM_CUSTOM_SETTING(id) \
    enum { fm_custom_setting_known_##id = FM_CUSTOM_SETTING_ID_##id }; \
    const unsigned int FM_CustomSettingFeature_##id = FM_CUSTOM_SETTING_FEATURE; \
    const struct FM_CustomSetting FM_CustomSetting_##id

/* Compact settings payload. A ratio holds both unsigned 16-bit components. */
struct FM_CustomValues {
    signed char value[FM_CUSTOM_NARROW_VALUES];
#if FM_CUSTOM_WIDE_VALUES
    unsigned char wide[FM_CUSTOM_WIDE_VALUES][4];
#endif
};
/* The live state of every setting custom settings control. */
struct FM_CustomSnapshot {
    unsigned int state[FM_CUSTOM_SETTINGS + FM_CUSTOM_WIDE_VALUES];
    unsigned int held;
};

int FM_CustomValues_get(const struct FM_CustomValues *values, unsigned int value);
void FM_CustomValues_set(struct FM_CustomValues *values, unsigned int value, int stored);
int FM_CustomValues_has(const struct FM_CustomValues *values, unsigned int id);
int FM_CustomValue_valid(unsigned int value, int stored);
const struct FM_CustomValue *FM_CustomValue_description(unsigned int value);
const struct FM_CustomChoices *FM_CustomValue_choices(unsigned int value);
int FM_CustomValue_count(unsigned int value);
int FM_CustomValue_option(unsigned int value, int position);
int FM_CustomValue_position(unsigned int value, int stored);

/* The owner, or null when its mod is not installed or its feature hidden. */
const struct FM_CustomSetting *FM_CustomSetting_owner(unsigned int id);

/* SETTING CONTROL. 1: GLOBAL, custom settings never touch the setting.
 * 0: FROM CUSTOM SETTING. Saved in the setting_control section. */
extern volatile int FM_CustomSetting_global[FM_CUSTOM_SETTINGS];
extern struct x70_settings_file FM_CustomSetting_controlSettings;
/* The row's value, 1 for GLOBAL, whether or not the owner is installed. */
int FM_CustomSetting_isGlobal(unsigned int id);
/* Custom settings control this setting: its owner is installed and its
 * row is FROM CUSTOM SETTING. */
int FM_CustomSetting_controlled(unsigned int id);

/* The menu row of value `value` (enum fm_custom_value_id) when custom
 * settings control its setting; null otherwise. */
const void *FM_CustomSettings_row(unsigned int value);

/* Whether FM_CustomSettings_row returns this row for any value. */
int FM_CustomSettings_hasRow(const void *row);

/* One setting's live values and their write, for consumers that read a
 * single setting (the Exif comment) and for tests. 0 without an owner. */
int FM_CustomSetting_current(unsigned int id, int *values);
int FM_CustomSetting_apply(unsigned int id, const int *values, int persist);

/* Every value at its default: what a file naming none of them holds. */
void FM_CustomValues_defaults(struct FM_CustomValues *values);
/* Which controlled settings an operation covers: all of them for a recall,
 * or only the effects on a developed frame for one development. */
enum FM_CustomScope { FM_CUSTOM_RECALL, FM_CUSTOM_DEVELOPMENT };
/* A set of custom settings, one element per enum fm_custom_setting_id: it
 * grows with FM_CUSTOM_SETTINGS. */
FM_BITS_DECLARE(FM_CustomSet, FM_CUSTOM_SETTINGS);
/* Read the live values of every controlled setting into `values`; the
 * others keep what `values` held. Sets `uncarried` (when not null) to the
 * controlled settings whose live state has no carried form, and returns
 * whether there are any. */
int FM_CustomSettings_capture(struct FM_CustomValues *values, struct FM_CustomSet *uncarried);
/* A recall, before it sets the stock settings: owners release theirs. */
void FM_CustomSettings_release(void);
/* Set every controlled setting in scope from `values`. */
void FM_CustomSettings_apply(const struct FM_CustomValues *values, int persist, enum FM_CustomScope scope);
/* Sets `differing` (when not null) to the controlled settings whose live values
 * differ from `values`, and returns whether any do. A live state with no
 * carried form is not a difference: custom settings could not save it. */
int FM_CustomSettings_differences(const struct FM_CustomValues *values, struct FM_CustomSet *differing);
/* Copy the values of the settings in `settings`. */
void FM_CustomValues_copy(struct FM_CustomValues *to, const struct FM_CustomValues *from,
                          const struct FM_CustomSet *settings);
/* Preview transactions: hold the live state of the controlled settings in
 * scope, then put it back without saving. */
void FM_CustomSettings_snapshot(struct FM_CustomSnapshot *snapshot, enum FM_CustomScope scope);
void FM_CustomSettings_restore(const struct FM_CustomSnapshot *snapshot);
/* Until the call with 0, custom settings control these although their rows say GLOBAL: an editor that
 * shows and sets the camera's own value does so. Within one call on the UI task; nothing is saved. */
void FM_CustomSettings_lend(const struct FM_CustomSet *settings);
#endif

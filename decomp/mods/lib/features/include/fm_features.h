/* Features a mod can hide from SHOOTING MENU > FUJIMOD > HIDE FEATURES.
 * A mod with a mod.json "feature" compiles with FM_FEATURE_KEY (its stable
 * key) and FM_FEATURE_HIDDEN_DEFAULT (1 when the build's profile hides it).
 * It declares its row once with FM_FEATURE("LABEL") and checks
 * FM_FEATURE_HIDDEN() wherever it would act: a hidden feature behaves as
 * stock, and lib/menu leaves out every item the mod declares. */
#ifndef FM_FEATURES_H
#define FM_FEATURES_H

#define FM_FEATURES_CAPACITY 64u
/* A feature row's .context: its key, with this bit when the build hides it. */
#define FM_FEATURE_HIDDEN_BY_DEFAULT 0x80000000u

#if defined(__aarch64__)
#include <stddef.h>

struct fm_feature_registration {
    unsigned int key;
    const char *label;
};

#ifdef FM_FEATURE_KEY
#define FM_FEATURE_HIDDEN() fm_feature_hidden(FM_FEATURE_KEY)
#define FM_FEATURE_JOIN2(a, b) a##b
#define FM_FEATURE_JOIN(a, b) FM_FEATURE_JOIN2(a, b)
#define FM_FEATURE(row_label) \
    const struct fm_feature_registration FM_FEATURE_JOIN(fm_feature_row_, FM_FEATURE_KEY) \
    __attribute__((section(".fm.feature_registry"), used)) = { \
        FM_FEATURE_KEY | (FM_FEATURE_HIDDEN_DEFAULT ? FM_FEATURE_HIDDEN_BY_DEFAULT : 0u), \
        row_label }
#endif
#else
#include "fm_event.h"
#include "fm_feature_events.h"
#include "x70_menu.h"

extern const struct x70_menu_item fm_features_page_item;
extern const struct x70_menu_choices fm_feature_choices;
#ifdef FM_XT20_STOCK_MENU
unsigned int fm_feature_display_value(const struct x70_menu_item *item);
int fm_feature_display_toggle(const struct x70_menu_item *item, int event);
#define FM_FEATURE_PRESENTATION \
    .activate = fm_feature_display_toggle, .value_resource_fn = fm_feature_display_value
#else
#define FM_FEATURE_PRESENTATION .dynamic_choices = &fm_feature_choices, .choice_capacity = 2
#endif

#ifdef FM_FEATURE_KEY
#define FM_FEATURE_HIDDEN() fm_feature_hidden(FM_FEATURE_KEY)
#define FM_FEATURE_JOIN2(a, b) a##b
#define FM_FEATURE_JOIN(a, b) FM_FEATURE_JOIN2(a, b)
#define FM_FEATURE_ROW FM_FEATURE_JOIN(fm_feature_row_, FM_FEATURE_KEY)
/* The row hides or shows a feature: no function for a button or for Q, where it would stand under the name of the
 * feature's own setting. EXR II lists only the rows that ask for a place. */
#ifdef A7_CARD_TARGET
#define FM_FEATURE_PLACES .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
#else
#define FM_FEATURE_PLACES
#endif
/* Keep startup identity/default data separate from the runtime menu row. The
 * label remains in the menu row, so this 32-bit registry stores only its key. */
#define FM_FEATURE(row_label) \
    const unsigned int FM_FEATURE_JOIN(fm_feature_registration_, FM_FEATURE_KEY) \
    __attribute__((section(".fm.feature_registry"), used, aligned(4))) = \
        FM_FEATURE_KEY | (FM_FEATURE_HIDDEN_DEFAULT ? FM_FEATURE_HIDDEN_BY_DEFAULT : 0u); \
    X70_MENU_ITEM_OF_FEATURE(FM_FEATURE_ROW, VALUE, 0) = { \
        .parent_item = &fm_features_page_item, .key = FM_FEATURE_KEY, .label = row_label, \
        .context = FM_FEATURE_KEY | (FM_FEATURE_HIDDEN_DEFAULT ? FM_FEATURE_HIDDEN_BY_DEFAULT : 0u), \
        FM_FEATURE_PLACES FM_FEATURE_PRESENTATION }
#endif
#endif

/* 1 while the feature is hidden; 0 for unknown keys. */
int fm_feature_hidden(unsigned int key);
/* Start loading feature preferences on the UI task. */
void fm_features_start(void);
#if !defined(__aarch64__)
extern volatile unsigned int fm_features_hidden_count;
#endif
/* The registered features of this image, for pages that list them: how many, the label of
 * feature `index` (its HIDE FEATURES row), whether it is hidden, and hiding or showing it
 * (1 when the set changed). */
unsigned int fm_features_count(void);
const char *fm_feature_label_at(unsigned int index);
int fm_feature_hidden_at(unsigned int index);
int fm_feature_set_hidden_at(unsigned int index, int hidden);
#endif

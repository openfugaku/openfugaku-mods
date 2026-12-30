/* Framework snapshots: stable names, with stock keys only in custom slots. */
#ifndef X70_STOCK_CHOICES_H
#define X70_STOCK_CHOICES_H
#include "../generated/stock_choices.generated.h"
typedef settings_stock_choices_t x70_stock_choice_snapshot;
#include "../generated/stock_choice_limits.generated.h"

/* custom != 0 includes only settings copied by the stock custom-profile list.
 * custom == 0 captures every registered extension, for transaction rollback. */
void x70_stock_choice_capture(x70_stock_choice_snapshot *, int custom);
int x70_stock_choice_validate(const x70_stock_choice_snapshot *, int custom);
int x70_stock_choice_restore(const x70_stock_choice_snapshot *, int custom, int persist);
/* 1 begins and 0 ends a change of the live choices that is not saved, such as a preview. */
void x70_stock_choice_restoring(int begin);
int x70_stock_choice_is_custom(unsigned int setting);
/* The extension key a snapshot holds for setting, or X70_MOD_VALUE_NONE. */
unsigned int x70_stock_choice_snapshot_key(const x70_stock_choice_snapshot *, unsigned int setting);
/* Add a registered extension for a legacy profile value when the snapshot
 * has no explicit choice for that setting. Returns 1 if added, 0 if no
 * extension matches or a choice is already present, and -22 if full. */
int x70_stock_choice_snapshot_add_profile_value(x70_stock_choice_snapshot *, unsigned int setting, unsigned int value);
/* Whether item is the entry x70_stock_choice_snapshot_add_profile_value adds
 * for setting's profile value. */
int x70_stock_choice_is_profile_value(const settings_stock_choices_values_item_t *item,
                                      unsigned int setting, unsigned int value);
/* Remove a snapshot's entries for the extensions of setting, so restoring it
 * keeps that setting's current stock value. stock_only removes only entries
 * that carry a stock fallback, keeping a named extension choice. */
void x70_stock_choice_snapshot_forget(x70_stock_choice_snapshot *, unsigned int setting, int stock_only);
/* Whether x70_stock_choice_snapshot_forget(setting, stock_only) removes item. */
int x70_stock_choice_entry_forgotten(const settings_stock_choices_values_item_t *item, unsigned int setting, int stock_only);
/* Verified stock copy fields, generated from the selected firmware routine. */
const unsigned int *x70_stock_custom_settings(unsigned int *count);
/* The setting's option picker owns the live input transaction. */
int x70_stock_choice_previewing(unsigned int setting);
/* For another framework surface that changes an owner's live state. */
void x70_stock_choice_changed(unsigned int setting);
#endif

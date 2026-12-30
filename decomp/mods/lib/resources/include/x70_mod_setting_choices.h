/* Native menu choice rows for the selected target ABI. */
#ifndef X70_MOD_SETTING_CHOICES_H
#define X70_MOD_SETTING_CHOICES_H
#include "x70_mod_settings.h"
#include "x70_qfn_tree.h"

/* Build real terminated 8-byte children and 32-byte records. Capacity includes
 * the child terminator; provide max(1,capacity-1) records for the stock fallback.
 * Card mode keeps word 0 zero: a value there escapes the card
 * behind a popup. Popup text always uses word 1. Refresh only while paused or
 * before stock enters the node; do not mutate an active list asynchronously. */
int x70_mod_setting_choices(unsigned int id, x70_qfn_child *children,
                           x70_qfn_record *records, unsigned int capacity, int card);

#endif

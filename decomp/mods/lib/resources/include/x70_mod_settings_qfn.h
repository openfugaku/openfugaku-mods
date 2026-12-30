/* Native Q/Fn tree presentation for mod settings. */
#ifndef X70_MOD_SETTINGS_QFN_H
#define X70_MOD_SETTINGS_QFN_H

#include "x70_mod_settings.h"
#include "x70_qfn_tree.h"

/* Build terminated 8-byte children and 32-byte records. Capacity includes the
 * child terminator; provide max(1, capacity-1) records for the stock fallback.
 * Card mode keeps word 0 zero; popup text uses word 1. Refresh only while
 * paused or before stock enters the node. */
int x70_mod_setting_choices(unsigned int id, x70_qfn_child *children,
                            x70_qfn_record *records, unsigned int capacity, int card);

#endif

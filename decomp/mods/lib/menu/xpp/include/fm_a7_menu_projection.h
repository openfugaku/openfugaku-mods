#ifndef FM_A7_MENU_PROJECTION_H
#define FM_A7_MENU_PROJECTION_H

/* The declaration reader resolves these fields against the selected stock
 * profile. The native engine still publishes and moves each row with its
 * own resource record. */
#ifndef FM_DECLARATIONS_READ
#include "fm_menu_a7_placements.generated.h"
#endif

#define FM_A7_ITEM_OCCURRENCE(record) \
    .parent = FM_A7_PARENT_##record, .setup_after_key = FM_A7_AFTER_##record
#define FM_A7_ENTRY_OCCURRENCE(record) \
    .setup_list = FM_A7_LIST_##record, .setup_after_key = FM_A7_AFTER_##record
#define FM_A7_BANK_OCCURRENCE(record) .custom_save_after_key = FM_A7_BANK_AFTER_##record

#endif

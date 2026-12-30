#ifdef XP4_TARGET
#include "fm_action.h"
#include "fm_menu_kind.h"
#include "fm_menu_declare.h"

/* Both appearances use the feature's native choices. The bank adapter owns
 * the edit-page appearance and its position in that page. */
FM_MENU(clarity_bank, VALUE(clarity));
FM_MENU_ATTACH(clarity_bank, OPTIONAL(AFTER(custom_edit.noise_reduction)), RECORD(clarity_entry));
#endif

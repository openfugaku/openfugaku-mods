/* focal/xpp-menu-model's SAVE CURRENT SETTINGS on the X-T4 2.12, which links no lib/custom-slots:
 * stock's profile copy from the current profile (8) into the slot. The lib.json "xpp"
 * "target_sources" wiring builds this file there and custom_save_slots.c on the X-T3, X-E4 and
 * X-S10. */
#include "focal_xt3_menu_model.h"

enum { CURRENT_PROFILE = 8 };
extern void ui_backup_copy_profile(unsigned int src, unsigned int dst, unsigned int mode);

void Focalized_xt3CustomSaveCurrent(unsigned int slot)
{
    ui_backup_copy_profile(CURRENT_PROFILE, slot, 0);
}

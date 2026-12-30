/* focal/xpp-menu-model's SAVE CURRENT SETTINGS on the bodies whose custom slots go through
 * lib/custom-slots (the X-T3, X-E4 and X-S10): the live settings go back to before the page, then the
 * slot service saves them. The lib.json "xpp" "target_sources" wiring builds this file there and
 * custom_save_profile_copy.c on the X-T4, so xt3_menu_model.c names no body. */
#include "focal_xt3_menu_model.h"
#include "fm_custom_slots_xp4.h"

void Focalized_xt3CustomSaveCurrent(unsigned int slot)
{
    const struct FM_CustomSlotCommand command = {
        .kind = FM_CUSTOM_SLOT_SAVE_LIVE, .bank = (FM_CustomSlotBank)slot,
    };
    Focalized_xt3MenuCustomLoadCurrent(); /* the live settings back to before the page */
    (void)FM_CustomSlotsCommand(FM_CustomSlotsXp4(), &command);
}

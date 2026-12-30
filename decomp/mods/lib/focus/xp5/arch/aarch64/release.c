#include "api.h"
#include "../../../include/fm_focus.h"
#include "fm_focus_xp5.h"
#include "x70mod.h"

extern bool FM_Focus_releaseOnHalfPressEnabled(void) __attribute__((weak));

/* Both stock half-press sites ask stock for the expansions to cancel. */
static uint32_t cancel_mask_on_half_press(uint32_t event)
{
    uint32_t mask = ui_expansion_cancel_mask(event);

    if (FM_Focus_releaseOnHalfPressEnabled && FM_Focus_releaseOnHalfPressEnabled()) {
        struct FM_FocusXp5State state = {
            ui_focus_magnification_policy, ui_focus_mode, ui_display_mode, ui_lcd_evf_mode, ui_record_mode,
        };
        mask = FM_FocusXp5_cancelMask(event, mask, &state);
    }
    return mask;
}

FM_HOOK_CALL(ui_record_s1, ui_expansion_cancel_mask, 1, cancel_mask_on_half_press);
FM_HOOK_CALL(ui_apply_s1, ui_expansion_cancel_mask, 1, cancel_mask_on_half_press);

#include "fm_focus_xp5.h"

enum {
    UI_S1 = 0x39,
    FOCUS_MODE_MANUAL = 0,
    DISPLAY_MODE_TWO_SCREENS = 0x0b,
    LCD_EVF_MODE_OVF_SWITCH = 3,
    RECORD_MODE_MOTION_JPEG = 0x2d,
    MAGNIFICATION_OFF = 0x0d,
    CANCEL_MAGNIFICATION = 1u << 9,
};

uint32_t FM_FocusXp5_cancelMask(uint32_t event, uint32_t stock_mask, const struct FM_FocusXp5State *state)
{
    if (event == UI_S1 && !(stock_mask & CANCEL_MAGNIFICATION) &&
        state->magnification_policy != MAGNIFICATION_OFF &&
        state->focus_mode == FOCUS_MODE_MANUAL &&
        state->display_mode != DISPLAY_MODE_TWO_SCREENS &&
        state->lcd_evf_mode != LCD_EVF_MODE_OVF_SWITCH &&
        state->record_mode != RECORD_MODE_MOTION_JPEG)
        return stock_mask | CANCEL_MAGNIFICATION;
    return stock_mask;
}

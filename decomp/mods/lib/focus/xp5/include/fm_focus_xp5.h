#ifndef FM_FOCUS_XP5_H
#define FM_FOCUS_XP5_H

#include <stdint.h>

/* The stock values the decision reads, taken by the hook at the half-press. */
struct FM_FocusXp5State {
    uint32_t magnification_policy;
    uint32_t focus_mode;
    uint32_t display_mode;
    uint32_t lcd_evf_mode;
    uint32_t record_mode;
};

/* Stock's mask of expansions to cancel for `event`, with the magnification bit added when
 * the event is the shutter half-press and stock is showing manual-focus magnification. */
uint32_t FM_FocusXp5_cancelMask(uint32_t event, uint32_t stock_mask, const struct FM_FocusXp5State *state);

#endif

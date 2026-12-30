/* Selected-body key contract for the XP4 bug-report presenter.
 *
 * The report is held and dismissed with the selected body's own scanner
 * keys; the X-T3 delete is 8251 while the X-T30 delete is 8250. The keys
 * therefore come from report_input_target.h, which input_contract.py
 * generates for the selected firmware, never from a literal. Keeping the
 * decision free of menu and timer dependencies lets a host test drive the
 * same contract the camera build uses.
 */
#ifndef FUJIMOD_REPORT_KEYS_H
#define FUJIMOD_REPORT_KEYS_H

#include "report_input_target.h"

enum {
    FM_REPORT_KEY_PASS = 0,
    FM_REPORT_KEY_ABSORB,
    FM_REPORT_KEY_DISMISS,
    FM_REPORT_KEY_START_HOLD,
    FM_REPORT_KEY_CANCEL_HOLD,
};

/* Key phases, equal to the input service's FM_INPUT_KEY_* values. */
enum {
    FM_REPORT_KEY_PHASE_PRESS = 0,
    FM_REPORT_KEY_PHASE_REPEAT = 0x40,
    FM_REPORT_KEY_PHASE_RELEASE = 0x80,
};

static inline int fm_report_key_action(unsigned int code, unsigned int phase,
                                       int visible, int enabled, int playback)
{
    if (visible) {
        /* DISP/BACK dismisses on its press; every other visible report key
         * that belongs to the report is absorbed so stock does not react. */
        if (code == FUJIMOD_REPORT_BACK_KEY)
            return phase == FM_REPORT_KEY_PHASE_PRESS ? FM_REPORT_KEY_DISMISS
                                                      : FM_REPORT_KEY_ABSORB;
        if (code == FUJIMOD_REPORT_PRIMARY_KEY)
            return FM_REPORT_KEY_ABSORB;
        return FM_REPORT_KEY_PASS;
    }
    /* A disabled shortcut and playback keep the button's own delete role. */
    if (!enabled || playback)
        return FM_REPORT_KEY_PASS;
    if (code == FUJIMOD_REPORT_PRIMARY_KEY) {
        if (phase == FM_REPORT_KEY_PHASE_PRESS)
            return FM_REPORT_KEY_START_HOLD;
        if (phase == FM_REPORT_KEY_PHASE_REPEAT)
            return FM_REPORT_KEY_ABSORB;
        if (phase == FM_REPORT_KEY_PHASE_RELEASE)
            return FM_REPORT_KEY_CANCEL_HOLD;
    }
    return FM_REPORT_KEY_PASS;
}

#endif

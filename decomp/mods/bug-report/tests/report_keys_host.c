/* Host checks for the XP4 presenter's body-selected report keys. */
#include <assert.h>
#include "report_keys.h"

_Static_assert(FUJIMOD_REPORT_PRIMARY_KEY == 8250u, "X-T30 delete is 8250");
_Static_assert(FUJIMOD_REPORT_BACK_KEY == 9u, "X-T30 DISP/BACK is 9");

int main(void)
{
    /* The X-T30 delete (8250) starts the hold; the X-T3's 8251 passes. */
    assert(fm_report_key_action(8250u, FM_REPORT_KEY_PHASE_PRESS, 0, 1, 0)
           == FM_REPORT_KEY_START_HOLD);
    assert(fm_report_key_action(8251u, FM_REPORT_KEY_PHASE_PRESS, 0, 1, 0)
           == FM_REPORT_KEY_PASS);
    assert(fm_report_key_action(FUJIMOD_REPORT_PRIMARY_KEY, FM_REPORT_KEY_PHASE_PRESS, 0, 1, 0)
           == FM_REPORT_KEY_START_HOLD);
    assert(fm_report_key_action(FUJIMOD_REPORT_PRIMARY_KEY, FM_REPORT_KEY_PHASE_REPEAT, 0, 1, 0)
           == FM_REPORT_KEY_ABSORB);
    assert(fm_report_key_action(FUJIMOD_REPORT_PRIMARY_KEY, FM_REPORT_KEY_PHASE_RELEASE, 0, 1, 0)
           == FM_REPORT_KEY_CANCEL_HOLD);
    /* DISP/BACK dismisses a visible report and passes through when hidden. */
    assert(fm_report_key_action(FUJIMOD_REPORT_BACK_KEY, FM_REPORT_KEY_PHASE_PRESS, 1, 1, 0)
           == FM_REPORT_KEY_DISMISS);
    assert(fm_report_key_action(FUJIMOD_REPORT_BACK_KEY, FM_REPORT_KEY_PHASE_PRESS, 0, 1, 0)
           == FM_REPORT_KEY_PASS);
    /* A visible report absorbs its own delete. */
    assert(fm_report_key_action(FUJIMOD_REPORT_PRIMARY_KEY, FM_REPORT_KEY_PHASE_PRESS, 1, 1, 0)
           == FM_REPORT_KEY_ABSORB);
    /* Disabled shortcut and playback leave the button stock. */
    assert(fm_report_key_action(FUJIMOD_REPORT_PRIMARY_KEY, FM_REPORT_KEY_PHASE_PRESS, 0, 0, 0)
           == FM_REPORT_KEY_PASS);
    assert(fm_report_key_action(FUJIMOD_REPORT_PRIMARY_KEY, FM_REPORT_KEY_PHASE_PRESS, 0, 1, 1)
           == FM_REPORT_KEY_PASS);
    /* An unrelated key always passes. */
    assert(fm_report_key_action(42u, FM_REPORT_KEY_PHASE_PRESS, 0, 1, 0)
           == FM_REPORT_KEY_PASS);
    return 0;
}

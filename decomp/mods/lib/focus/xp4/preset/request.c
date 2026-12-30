/* snap-focus on the X-Processor 4: the native absolute MF request.
 *
 * The same four steps as xpp/request.c: check stock's release eligibility, write the SNAPMF target, run stock's
 * focus execution with policy 3 (SNAPMF) and read its dispatch candidate. Stock's own policy-3 handler makes the
 * same calls in the same order. From there stock carries the target: UI -> REC (SNAPMF) -> imaging worker -> lens
 * service, which resolves it (lens_resolved_focus_target) and drives the lens (lens_body_focus_position reads it
 * back). */
#include "request.h"

extern volatile unsigned char ui_mode;
extern volatile short mf_absolute_reference_target;
extern volatile short lens_body_focus_position;
extern volatile short lens_resolved_focus_target;
extern int ui_update_record_release_eligibility(int policy);
extern void ui_request_record_focus_execution(unsigned int policy);
extern int ui_record_control_dispatch_candidate(void);

enum { UI_MODE_REC = 3, POLICY_SNAPMF = 3 };

static int rec_screen(void) { return ui_mode == UI_MODE_REC; }

int FM_FocusXp4_submitReference(int reference, int *result)
{
    if (!result || reference <= -32768 || reference > 32767 || reference == FM_FOCUS_XP4_UNSET_TARGET ||
        !rec_screen()) return 0;
    if (!ui_update_record_release_eligibility(0)) return 0;
    /* The eligibility check can run other stock code: the REC screen must still be up before the target is
     * written. */
    if (!rec_screen()) return 0;
    mf_absolute_reference_target = (short)reference;
    ui_request_record_focus_execution(POLICY_SNAPMF);
    *result = ui_record_control_dispatch_candidate();
    return 1;
}

int FM_FocusXp4_focusPosition(void) { return lens_body_focus_position; }

int FM_FocusXp4_resolvedTarget(void) { return lens_resolved_focus_target; }

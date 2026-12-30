#include "api.h"
#include "x70mod.h"
#include "af_math.h"
#include "fm_event.h"
#include "../../include/fm_focus_af.h"
#include "x70_af_inputs.h"
X70_SHARED void (*x70_af_decision_observer)(void);
FM_NOTICE_EVENT_DEFINE(FM_FocusAfDecided);
/* Replaces stock's call and retains the stock callee ABI. The observer sees
 * the decision a feature may have changed. */
void x70_af_decide(void)
{
    s54_decide_s1_hybrid_outcome();
    FM_FocusAfDecided_emit();
    if (x70_af_decision_observer) x70_af_decision_observer();
}
FM_HOOK_BL((unsigned int)&s53c_s1_decide_result + 0xc, x70_af_decide);

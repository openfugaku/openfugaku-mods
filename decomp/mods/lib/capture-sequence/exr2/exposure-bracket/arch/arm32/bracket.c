#include "x70mod.h"
#include "ui/record/ui_input_settings.h"
#include "../../../../include/fm_exposure_bracket.h"

#define AE_BKT_DRIVE 4              /* ui_input_settings.cont_mode: MODE_CONTINUOUS_AE_BRACKET */
#define AE_BKT_OPERATION 2          /* conversion_select_operation for AE BKT */

/* X-E2S 1.11 record_capture_request_state around the bracket plan
 * (record_prepare_capture_mode_defaults, 0x01168f08): the step code from
 * the capture configuration at +0x2c, halfword offsets from +0x2a8, the
 * frame count at +0x2d0 and the value pointers after it. The X70 keeps
 * the step code at +0x24. */
struct ae_bkt_plan {
    unsigned char reserved_0[0x2c];
    int step_code;
    unsigned char reserved_30[0x2a8 - 0x30];
    short offsets[2];
    short negative;
    unsigned short reserved_2ae;
    unsigned int selection[2];
    unsigned int reserved_2b8[3];
    unsigned int defaults[3];
    unsigned int count;
    struct { void *value; unsigned int reserved; } references[3];
};
_Static_assert(__builtin_offsetof(struct ae_bkt_plan, count) == 0x2d0, "plan count");
_Static_assert(__builtin_offsetof(struct ae_bkt_plan, defaults) == 0x2c4, "plan defaults");
extern struct ae_bkt_plan ae_bkt_plan __asm__("record_capture_request_state");
extern unsigned int conversion_select_operation(int selection, int category, int override);
extern int conversion_select_step_offset(int selection);

static FM_ExposureBracketPlan bracket_plan;
void FM_CaptureSequence_exposureBracket(FM_ExposureBracketPlan plan) { bracket_plan = plan; }

bool FM_CaptureSequence_exposureBracketDrive(void) { return ui_input_settings.cont_mode == AE_BKT_DRIVE; }

void record_prepare_capture_mode_defaults(int selection, int category, int override)
{
    struct ae_bkt_plan *plan = &ae_bkt_plan;
    unsigned int mode, index;
    plan->references[0].value = &plan->offsets[0];
    plan->offsets[0] = 0;
    mode = conversion_select_operation(selection, category, override);
    if (mode == 5) {
        plan->count = 2;
        plan->references[0].value = &plan->selection[0];
        plan->references[1].value = &plan->selection[1];
        plan->selection[0] = 0;
        plan->selection[1] = 1;
        return;
    }
    if (mode == 13) {
        plan->count = 3;
        for (index = 0; index < 3; index++) {
            plan->references[index].value = &plan->defaults[index];
            plan->defaults[index] = index + 1;
        }
        return;
    }
    if (mode != AE_BKT_OPERATION) {
        plan->count = 1;
        return;
    }
    plan->count = 3;
    plan->references[1].value = &plan->offsets[1];
    plan->references[2].value = &plan->negative;
    int16_t offsets[3];
    if (!bracket_plan || !bracket_plan(offsets)) {
        plan->offsets[1] = (short)conversion_select_step_offset(plan->step_code);
        plan->negative = (short)-conversion_select_step_offset(plan->step_code);
        return;
    }
    plan->offsets[0] = offsets[0];
    plan->offsets[1] = offsets[1];
    plan->negative = offsets[2];
}
FM_OVERRIDE(record_prepare_capture_mode_defaults);

#include "x70mod.h"
#include "fm_hook.h"
#include "../../../../include/fm_exposure_bracket.h"

extern volatile short record_ae_bkt_offsets[3];
extern unsigned int conversion_select_operation(unsigned int drive,
    unsigned int category, unsigned int override) __attribute__((long_call));

static FM_ExposureBracketPlan bracket_plan;
void FM_CaptureSequence_exposureBracket(FM_ExposureBracketPlan plan) { bracket_plan = plan; }

/* The selected drive is not read here. */
bool FM_CaptureSequence_exposureBracketDrive(void) { return true; }

int FM_CaptureSequence_bracketPlanned(unsigned int *args);
FM_ARM32_LONG_ENTRY_ARGS(record_prepare_capture_mode_defaults, FM_CaptureSequence_bracketPlanned);

int FM_CaptureSequence_bracketPlanned(unsigned int *args)
{
    int16_t offsets[3];
    unsigned int frame;
    if (args[0] != XPP_AE_BKT_DRIVE || !bracket_plan ||
        conversion_select_operation(args[0], args[1], args[2]) != XPP_AE_BKT_OPERATION ||
        !bracket_plan(offsets))
        return 0;

    /* Stock installs three frame references to this offset array. Preserve
     * those references and the count, then publish the selected offsets. */
    FM_ENTRY_ARGS_STOCK(FM_CaptureSequence_bracketPlanned, void (unsigned int, unsigned int,
        unsigned int, unsigned int))(args[0], args[1], args[2], args[3]);
    for (frame = 0; frame < 3; ++frame) record_ae_bkt_offsets[frame] = offsets[frame];
    return 1;
}

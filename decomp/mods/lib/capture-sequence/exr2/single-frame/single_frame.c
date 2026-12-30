#include "x70mod.h"
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"
#include "../../include/fm_capture_sequence.h"

#define SINGLE_DRIVE 0              /* ui_input_settings.cont_mode: STILL IMAGE */

bool FM_CaptureSequence_isSingleFrame(void) { return FM_UI_INPUT(cont_mode) == SINGLE_DRIVE; }

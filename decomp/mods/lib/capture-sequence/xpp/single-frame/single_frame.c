#include "x70mod.h"
#include "../../include/fm_capture_sequence.h"

/* Stock's INPUT block, the live shooting settings: eContMode is its byte 4
 * (X-T20 input_cont_mode; the target files cite each body's block). */
extern volatile unsigned char input_settings[];
enum { CONT_MODE = 4, STILL_IMAGE = 0 };

bool FM_CaptureSequence_isSingleFrame(void) { return input_settings[CONT_MODE] == STILL_IMAGE; }

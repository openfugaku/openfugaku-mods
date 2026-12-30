/* Stock's storage device word: 0 for an SD card that is in, 1 for one that is
 * out (X-E2 4.11). */
#include "../../include/fm_cardio_exr2.h"

int FM_CardioExr2_isSdCard(int device) { return device == 0; }

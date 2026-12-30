/* Stock's storage device word: -1 while no SD card is selected. */
#include "../../include/fm_cardio_exr2.h"

int FM_CardioExr2_isSdCard(int device) { return device != -1; }

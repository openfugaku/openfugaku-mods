#ifndef FM_BURST_LOAN_H
#define FM_BURST_LOAN_H

#include "../../include/fm_burst_settings.h"

#define SETTING_QUALITY 0x190
#define SETTING_SHUTTER_TYPE 0x266
#define SETTING_DRIVE 0x268
#define SETTING_ADVANCED 0x275      /* ADVANCED MODE, a leaf of DRIVE */
#define SETTING_RATE 0x2f8

/* Note the user's stored values before the loan sets its own. Zero when DRIVE
 * is the user's, so its menu row has to be noted too. */
int FM_BurstSettings_note(void);
/* Stock's copy of its settings bank into the image it saves to flash. */
void FM_BurstSettings_save(void *image, const void *bank, unsigned int size);

#endif

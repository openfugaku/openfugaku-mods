#ifndef FM_CARDIO_EXR2_MEDIUM_H
#define FM_CARDIO_EXR2_MEDIUM_H

#include <stdbool.h>

/* presence.c tells medium.c what stock's key scanner and storage service did. */
void FM_CardioMedium_removed(void);     /* the SD card left the slot */
void FM_CardioMedium_closed(void);      /* stock released the storage device */
void FM_CardioMedium_opening(void);     /* stock begins to open its workspace, with or without a close */
/* Stock opened its storage workspace, so the SD card's identity has been read
 * for this mount. True: usable now. False: it is being compared, and medium.c
 * calls FM_CardioMedium_ready afterwards. */
bool FM_CardioMedium_mounted(void);
bool FM_CardioMedium_decided(void);     /* false: the SD card is being compared */
void FM_CardioMedium_ready(void);       /* presence.c: publish the mount */

#endif

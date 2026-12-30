/* Confirming the release that started is one operation on one SD card: read its
 * files, write STATE.JSN, close the session in HEALTH.JSN. When a step fails,
 * also because another SD card is in by then or a computer changed this one,
 * all of it starts over with the SD card that is in the camera. */
#ifndef FM_RELEASE_ATTEMPTS_H
#define FM_RELEASE_ATTEMPTS_H

#include <stdbool.h>

enum { FM_RELEASE_ATTEMPTS = 8 };

void FM_ReleaseAttempts_run(void);

/* The steps, which runtime.c defines. */
/* Wait until an SD card can be used; that takes no attempt. False: stop. */
bool FM_ReleaseAttempt_waitForSdCard(void);
/* True: nothing is left to do, or to retry, for this step. */
bool FM_ReleaseAttempt_confirm(bool last);
bool FM_ReleaseAttempt_close(void);
void FM_ReleaseAttempt_pause(unsigned int milliseconds);

#endif

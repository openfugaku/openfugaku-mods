#ifndef FM_REC_DELIVERY_SETTINGS_H
#define FM_REC_DELIVERY_SETTINGS_H

#include <stddef.h>

/* Nonblocking snapshots for menu rendering. Copy a terminated UTF-8 display
 * name and return nonzero if paired. NULL, 0 queries pairing only. Status is
 * a stable display string of at most 47 bytes. Publish asynchronous changes
 * with FM_MenuChanged_emit() after releasing locks. */
int FM_RecDelivery_phoneName(char *out, size_t capacity);
unsigned int FM_RecDelivery_queueCount(void);
const char *FM_RecDelivery_transferStatus(void);

int FM_RecDelivery_canConnect(void);
void FM_RecDelivery_connect(void);

/* Forget and cancel keep the page open. */
void FM_RecDelivery_forgetPhone(void);
void FM_RecDelivery_cancelQueue(void);

#endif

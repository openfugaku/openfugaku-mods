#ifndef FM_SD_EARLY_H
#define FM_SD_EARLY_H
#include <stdint.h>

/* Restricted read-only session before application services. Always finish
 * the attempt, including a partial initialization, before returning to stock. */
int FM_SDHost_startRead(void);
int FM_SDHost_readEarly(uint32_t lba, uint32_t sectors, void *data);
void FM_SDHost_endRead(void);
#endif

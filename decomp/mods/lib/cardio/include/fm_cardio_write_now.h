#ifndef FM_CARDIO_WRITE_NOW_H
#define FM_CARDIO_WRITE_NOW_H

/* X-Processor 5: create or replace the file `name` (8.3, in the SD card's root)
 * on the calling task and close it before returning, for work that cannot wait
 * for a job (lib/power's FM_PowerOffStarting). Only on the UI task or the
 * storage task: stock's file functions fail elsewhere.
 *
 * It takes no job, so it neither waits for one in flight nor checks the medium:
 * a caller that writes data read from the SD card asks FM_CardioCheckMedium first.
 *
 * Returns 0, one of the values below or stock's file status. */
enum { FM_CARDIO_WRITE_NOW_NO_SD_CARD = -1, FM_CARDIO_WRITE_NOW_SHORT = -2, FM_CARDIO_WRITE_NOW_BAD_NAME = -3 };
int FM_Cardio_writeNow(const char *name, const void *data, unsigned int size);

#endif

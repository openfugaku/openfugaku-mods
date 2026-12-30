#ifndef FM_CARDIO_CAPTURE_H
#define FM_CARDIO_CAPTURE_H

/* X-Processor 5 only: a series of pictures that stock shoots and saves, as its
 * shooter sees it. A body that cannot hold links no caller.
 *
 * Stock's table of open files shows a picture only from its open to its close.
 * Within a series it is empty between two pictures, while later ones still wait
 * in memory. Whoever starts the series holds the SD card for it (1) and lets go
 * at its end (0). No job starts meanwhile, nor after it until stock has had no
 * file open for 2 s in a row, at most 60 s. Each start answers
 * FM_CARDIO_REFUSED and FM_Cardio_busy 1, as for a busy queue, and an
 * FM_CardJobCompleted without a job follows at the end. A hold nobody lets go
 * ends after 30 min. */
void FM_Cardio_captureHold(int on);
/* 1 while a job would be refused for it, so that a caller need not ask. */
int FM_Cardio_captureHeld(void);

#endif

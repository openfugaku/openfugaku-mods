#ifndef FM_STILL_JPEG_ULTRAFINE_H
#define FM_STILL_JPEG_ULTRAFINE_H

#include <stdbool.h>

/* ULTRAFINE and ULTRAFINE+RAW: a still JPEG quality finer than stock's
 * finest, as choices of stock's IMAGE QUALITY. Stock holds FINE or FINE+RAW
 * underneath; the provider keeps the choice, gives the picture a larger
 * output budget and charges that budget in the shots stock counts as left.
 * Offer it once at startup (FM_BootSettings), and again when that changes.
 * Withdrawn, stills are saved at stock's quality and the choice is kept. */
void FM_StillJpeg_offerUltrafine(bool offered);

/* The next still is saved at that quality. Any task, either core. */
bool FM_StillJpeg_ultrafineSelected(void);

#endif

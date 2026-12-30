#ifndef FM_DEVELOPMENT_NOISE_FLOOR_H
#define FM_DEVELOPMENT_NOISE_FLOOR_H

#include <stdbool.h>

/* Noise reduction of stills below the lowest level stock's NOISE REDUCTION
 * lists. The levels are the ones the body's engine can make, so the provider
 * names them, adds them to stock's setting under its lowest level and keeps
 * the choice; stock holds its own lowest level underneath:
 *   EXR II, below -2: LUMA NR OFF, COLOR NR LOW, SPECKLE NR ONLY, NR OFF;
 *   X-Processor Pro, below -4: NR LOW, NR OFF;
 *   X-Processor 4, below -4: LUMA NR OFF, COLOR NR LOW.
 * Offer them once at startup (FM_BootSettings), and again when that changes.
 * Withdrawn, stills develop at stock's level and the choice is kept. */
void FM_Development_offerNoiseFloor(bool offered);

#endif

#ifndef FM_RAW_PHOTOMETRY_CHOICE_H
#define FM_RAW_PHOTOMETRY_CHOICE_H

#include <stdbool.h>

/* RAW HIGHLIGHT follows HIGHLIGHT in stock's PHOTOMETRY setting and shares its
 * saved value (fm_photometry_choices.h). */
void FM_PhotometryChoices_offerRawHighlight(bool offered);

/* Centi-EV from the still target to where this body's RAW green clips. */
int FM_PhotometryChoices_rawClipOffset(void);

#endif

/* Two exposure modes added to stock's PHOTOMETRY setting. The provider keeps
 * the choice with stock's own, saves it, and marks each metering request the
 * mode applies to, so a metering policy sees which one it was taken for. */
#ifndef FM_EXPOSURE_ADDED_PHOTOMETRY_H
#define FM_EXPOSURE_ADDED_PHOTOMETRY_H

#include <stdbool.h>

enum FM_AddedPhotometry {
    FM_ADDED_PHOTOMETRY_NONE,
    /* A choice beside MULTI, SPOT and AVERAGE. */
    FM_ADDED_PHOTOMETRY_HIGHLIGHT,
    /* Offered while IMAGE QUALITY records RAW; otherwise the choice is kept
     * and HIGHLIGHT is in effect. While it is in effect exposure runs at DR100
     * and automatic sensitivity stays at its base, and the saved DYNAMIC RANGE
     * and ISO are untouched. */
    FM_ADDED_PHOTOMETRY_RAW,
};

/* Offer or withdraw a choice, from startup (FM_BootSettings) and whenever that
 * changes. A choice never offered does not exist. RAW needs a body whose
 * exposure input is located. */
void FM_Exposure_offerHighlightPhotometry(bool offered);
void FM_Exposure_offerRawPhotometry(bool offered);

/* The added mode the next metering request has to be marked with. NONE while
 * stock's own mode applies, or where stock's request already carries the mode.
 * Runs on stock's exposure task. */
enum FM_AddedPhotometry FM_Exposure_requestedPhotometry(void);

/* How far above the still target this body's RAW green clips, in centi-EV. */
int FM_Exposure_rawClipOffset(void);

#endif

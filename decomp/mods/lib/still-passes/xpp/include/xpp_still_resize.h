#ifndef FM_XPP_STILL_RESIZE_H
#define FM_XPP_STILL_RESIZE_H

#define FM_XPP_STILL_RESIZE_OWNED (1u << 31)

/* Apply the ordinary still passes before stock derives the secondary images.
 * The channel describes the full JPEG source. Returns the ownership flag and
 * participating passes, or zero when the normal primary begin should run. */
unsigned int FM_XppStill_runResize(const unsigned int channel[6], const unsigned char *shot);

/* The look on the 320-pixel preview of a shot whose main JPEG is processed at its own begin. The
 * JPEG task has a 3 KB stack that the passes nearly fill, so nothing but the chain is live while
 * they run: smallPrepare returns the preview's channel at the thumbnail's begin (else NULL), and
 * smallFinish derives the thumbnail after a run that changed the preview. */
const unsigned int *FM_XppStill_smallPrepare(const unsigned char *request, const unsigned char **shot);
void FM_XppStill_smallFinish(void);

/* Consume an upstream run only for its matching, synchronous primary encode. */
unsigned int FM_XppStill_takeResize(const unsigned char *request);

#endif

#ifndef FM_EXPOSURE_BRACKET_H
#define FM_EXPOSURE_BRACKET_H

#include <stdbool.h>
#include <stdint.h>

/* The three exposures of stock's AE BKT, in shooting order: plan fills each
 * frame's offset in 1/100 EV and returns true, or returns false for stock's
 * own bracket. Asked when stock plans a press. Call once, at boot. The camera
 * parts that located stock's bracket plan define these; a body without one
 * leaves out the features that call them. */
typedef bool (*FM_ExposureBracketPlan)(int16_t offsets[3]);
void FM_CaptureSequence_exposureBracket(FM_ExposureBracketPlan plan);

/* False while the camera is known to be in another drive than AE BKT. */
bool FM_CaptureSequence_exposureBracketDrive(void);

#endif

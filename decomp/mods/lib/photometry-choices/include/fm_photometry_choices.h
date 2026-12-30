#ifndef FM_PHOTOMETRY_CHOICES_H
#define FM_PHOTOMETRY_CHOICES_H

#include <stdbool.h>

/* FM_PHOTOMETRY_CHOICES_LEVEL: 1 where the owner may choose how brightly
 * HIGHLIGHT places the brightest region. */
#ifndef __has_include
#define __has_include(header) 0
#endif
#if __has_include(<target/fm_photometry_level.h>)
#include <target/fm_photometry_level.h>
#endif
#ifndef FM_PHOTOMETRY_CHOICES_LEVEL
#define FM_PHOTOMETRY_CHOICES_LEVEL 0
#endif

/* HIGHLIGHT and RAW HIGHLIGHT (photometry-choices/raw) share stock's
 * PHOTOMETRY setting and one saved value; each mod offers its own. */
void FM_PhotometryChoices_offerHighlight(bool offered);

/* The METERING_JOB_FLAGS mark of the choice in effect: a metering policy's
 * selection_flags. */
unsigned int FM_PhotometryChoices_jobFlags(void);

#endif

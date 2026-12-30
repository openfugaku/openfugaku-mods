#ifndef FM_LENS_H
#define FM_LENS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "fm_lens_observation.h"

/* Copy the mounted lens's reported identity and return its mount reference.
 * The caller supplies mount and size. If the identity is unavailable or the
 * destination is too short, no bytes are written and the mount is zero.
 * A null destination returns false and reports the required size. */
bool FM_Lens_readIdentity(FM_LensMount *mount, uint8_t *bytes,
                          size_t capacity, size_t *size);

/* The attached lens's 35 mm-equivalent focal length at its current zoom, in
 * hundredths of a millimeter, as the body knows it now; zero when it does
 * not (no lens data, or a body without a located source). Read it each time
 * it is shown: it follows zoom and lens changes. */
uint32_t FM_Lens_equivalentFocalLength(void);

#endif

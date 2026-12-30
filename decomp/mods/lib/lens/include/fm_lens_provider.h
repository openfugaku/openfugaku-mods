#ifndef FM_LENS_PROVIDER_H
#define FM_LENS_PROVIDER_H

#include <stdint.h>

/* A body's lens provider, selected through its library wiring. Without one,
 * the defaults in no_provider.c report nothing known. */
uint32_t FM_LensProvider_equivalentFocalLength(void);

#endif

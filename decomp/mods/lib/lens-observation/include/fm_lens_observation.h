#ifndef FM_LENS_OBSERVATION_H
#define FM_LENS_OBSERVATION_H

#include <stdint.h>

/* Zero values are unavailable. These references carry no optical units. */
typedef struct { uint32_t value; } FM_LensMount;
typedef struct {
    FM_LensMount mount;
    uint32_t sequence;
} FM_ReportedAperture;

#endif

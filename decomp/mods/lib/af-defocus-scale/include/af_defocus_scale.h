/* Pure policy for bypassing the stock AF-C Phase-1 50% defocus halving (config key 0x519f)
 * outside a small in-focus deadband. No firmware addresses, no I/O, host-testable in C. */
#ifndef FM_AF_DEFOCUS_SCALE_H
#define FM_AF_DEFOCUS_SCALE_H

#include <stddef.h>
#include <stdint.h>

#define FM_AF_DEFOCUS_SCALE_MAGIC 0x46443531u /* "15DF" */
#define FM_AF_DEFOCUS_SCALE_VERSION 1u
#define FM_AF_DEFOCUS_SCALE_DEFAULT_DEADBAND 4
#define FM_AF_DEFOCUS_SCALE_OVERRIDE 100u

typedef struct {
    uint32_t magic;          /* 0x00 FM_AF_DEFOCUS_SCALE_MAGIC */
    uint32_t version;        /* 0x04 FM_AF_DEFOCUS_SCALE_VERSION */
    volatile uint32_t enabled;        /* 0x08 0 = stock passthrough, 1 = bypass outside deadband */
    volatile int32_t deadband;        /* 0x0c |defocus| < deadband keeps stock scale (default 4) */
    volatile uint32_t override_scale; /* 0x10 scale percentage when bypassing (default 100) */
    uint32_t calls;          /* 0x14 total hook invocations */
    uint32_t bypassed;       /* 0x18 invocations that returned override_scale */
    uint32_t passthrough;    /* 0x1c invocations that returned stock_scale */
    int32_t last_defocus;    /* 0x20 most recent signed defocus seen */
    uint32_t last_scale;     /* 0x24 most recent scale returned */
} FM_AfDefocusScaleState;

_Static_assert(sizeof(FM_AfDefocusScaleState) == 0x28, "FM_AfDefocusScaleState layout");
_Static_assert(offsetof(FM_AfDefocusScaleState, enabled) == 0x08, "enabled offset");
_Static_assert(offsetof(FM_AfDefocusScaleState, calls) == 0x14, "calls offset");
_Static_assert(offsetof(FM_AfDefocusScaleState, last_scale) == 0x24, "last_scale offset");

void FM_AfDefocusScale_init(FM_AfDefocusScaleState *state, uint32_t enabled);
uint32_t FM_AfDefocusScale_select(uint32_t enabled, int32_t defocus, int32_t deadband,
                                  uint32_t override_scale, uint32_t stock_scale);
uint32_t FM_AfDefocusScale_apply(FM_AfDefocusScaleState *state, int32_t defocus, uint32_t stock_scale);

#endif /* FM_AF_DEFOCUS_SCALE_H */

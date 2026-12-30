#ifndef XP5_XH2_HOST_H
#define XP5_XH2_HOST_H
#include "sd_host.h"

struct xp5_xh2_host_trace {
    volatile uint32_t gate;
    volatile uint32_t phase;
    volatile uint32_t power_last;
    volatile uint32_t property_base_low;
    volatile uint32_t property_base_high;
    volatile uint32_t property_byte;
    volatile uint32_t present_last;
};
extern struct xp5_xh2_host_trace xp5_xh2_host_trace;

int xp5_xh2_host_continue(uintptr_t host_base, uintptr_t gate_address,
                          uint32_t poll_limit, sd_wait_fn delay, void *context);
#endif

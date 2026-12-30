/* Front-end channel 3 power, kept on together with channel 2 (NOTES.md). */
#include <stdint.h>

#include "api.h"
#include "fm_hook.h"
#include "fm_movie_size.h"
#include "../include/fm_movie_readout.h"

/* +0 FLAG, +4 RUN, +8 OWN (hooks.S) */
extern uint32_t FM_MovieReadoutXp5_vars[];
#define RUN FM_MovieReadoutXp5_vars[1]
#define OWN FM_MovieReadoutXp5_vars[2]

#define CH2 0x40u
#define CH3 0x80u
#define CHANNELS 0xf0u
#define REC_WIDTH 3072          /* 3K: the one size ch3 records (hooks.S REC_W) */

static void power_on(uint64_t a0, uint32_t mask)
{
    if (mask & CHANNELS) {
        if (FM_MovieSize_selectedWidth() == REC_WIDTH && (mask & CH2) && !(mask & CH3)) {
            mask |= CH3;
            OWN = 1;
        } else {
            OWN = 0;
        }
    }
    FM_STOCK(imgdc_device_resource_request)(a0, mask);
}
FM_HOOK_ENTRY(imgdc_device_resource_request, power_on);

static void power_off(uint64_t a0, uint32_t mask)
{
    if ((mask & CH2) && OWN) {
        mask |= CH3;
        OWN = 0;
        RUN = 0;
    }
    FM_STOCK(xm5_fe_power_off)(a0, mask);
}
FM_HOOK_ENTRY(xm5_fe_power_off, power_off);

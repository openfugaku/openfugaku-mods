/* The boot health decision. No I/O; see include/fm_boot_health.h. */
#include "fm_boot_health.h"

#define UNCLEAN_MAX 1000

enum FM_BootHealthVerdict FM_BootHealth_begin(const struct FM_BootHealth *previous,
                                              int slot, int gen, int confirmed,
                                              struct FM_BootHealth *next)
{
    int unclean = 0;
    if (previous && previous->present && previous->open &&
        previous->slot == slot && previous->gen == gen) {
        unclean = previous->unclean + 1;
        if (unclean > UNCLEAN_MAX) unclean = UNCLEAN_MAX;
    }
    if (confirmed && unclean >= FM_BOOT_HEALTH_UNCLEAN_LIMIT) {
        FM_BootHealth_closed(slot, gen, next);
        return FM_BOOT_HEALTH_ABANDON;
    }
    next->present = 1;
    next->slot = slot;
    next->gen = gen;
    next->open = 1;
    next->unclean = unclean;
    return FM_BOOT_HEALTH_BOOT;
}

void FM_BootHealth_closed(int slot, int gen, struct FM_BootHealth *next)
{
    next->present = 1;
    next->slot = slot;
    next->gen = gen;
    next->open = 0;
    next->unclean = 0;
}

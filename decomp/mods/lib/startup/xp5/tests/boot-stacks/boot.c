/* Records the stack pointer each XP5 boot event runs its subscribers on. */
#include "fm_event.h"

volatile unsigned long observed_sp[3];

#define OBSERVE(name, index)                                             \
    static void name(void)                                               \
    {                                                                    \
        __asm__ volatile("mov %0, sp" : "=r"(observed_sp[index]));       \
    }

OBSERVE(settings, 0)
OBSERVE(screen_on, 1)
OBSERVE(background, 2)

FM_ON(FM_BootSettings, settings);
FM_ON(FM_BootScreenOn, screen_on);
FM_ON(FM_BootBackground, background);

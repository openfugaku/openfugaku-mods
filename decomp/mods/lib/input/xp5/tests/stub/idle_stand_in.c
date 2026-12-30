/* Host stand-in for stock's inactivity timer (idle.c) for checks that do not
 * look at it: no timer runs, so no restart is asked for. A check that does
 * defines both itself. */
#include <stdint.h>

__attribute__((weak)) uint32_t check_idle_timer;
__attribute__((weak)) void check_idle_restart(void) {}

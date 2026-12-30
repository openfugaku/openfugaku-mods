/* Stock's inactivity timer for a key the filters kept (keys.h,
 * FM_InputXp5_keptActivity). Stock keeps the timer's handle in its UI work
 * area (UI_IDLE_TIMER, zero while no timer runs) and restarts it from its
 * message dispatch with UI_IDLE_RESTART, which deletes the running timer and
 * creates it anew with the time AUTO POWER OFF names
 *. The
 * delivery path runs on the UI task inside stock's message step, where
 * stock's dispatch calls the same routine. Only a running timer is
 * restarted: where stock stopped its timer (a cable, AUTO POWER OFF OFF, its
 * own shutdown), a kept key starts none. */
#include <stdint.h>
#include "keys.h"
#include "input_xp5_target.generated.h"

typedef void (*idle_restart_fn)(void);

void FM_InputXp5_keptActivity(void)
{
    ++FM_InputXp5_state.kept_activity;
    if (!*(const volatile uint32_t *)(uintptr_t)INPUT_XP5_UI_IDLE_TIMER)
        return;
    ((idle_restart_fn)(uintptr_t)INPUT_XP5_UI_IDLE_RESTART)();
    ++FM_InputXp5_state.idle_restarts;
}

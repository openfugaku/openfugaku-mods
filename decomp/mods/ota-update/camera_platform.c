/* X70 clock, delay and auto-power-off hold for the update flow. */
#include "ota_update_platform.h"

#include "fm_power_hold.h"
#include "x70_lifetime.h"

#ifdef XPP_TARGET
extern int dispatch_get_milliseconds(int *milliseconds);
extern int dispatch_delay_request(int milliseconds);
#else
extern void dispatch_get_ticks(int *ticks);
#endif

#ifndef XPP_TARGET
static struct x70_task delay_task;
#endif
static int power_held;

uint32_t x70_ota_update_now_ms(void)
{
#ifdef XPP_TARGET
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    return (uint32_t)milliseconds;
#else
    int ticks = 0;
    dispatch_get_ticks(&ticks);
    return (uint32_t) ticks * 10u;
#endif
}

void x70_ota_update_delay(void)
{
#ifdef XPP_TARGET
    (void)dispatch_delay_request(10);
#else
    x70_task_sleep(&delay_task, 1);
#endif
}

/* The extension's fini stops the task the update flow sleeps in. */
int FM_SetupUpdates__stop_delay(void)
{
#ifdef XPP_TARGET
    return 0;
#else
    return x70_task_stop(&delay_task) == 0 ? 0 : 1;
#endif
}

/* The job holds off auto power-off (lib/power-hold) while it runs. */
int x70_ota_update_power_hold(void)
{
    if (power_held) return 0;
    if (FM_PowerHold_take() != 0) return -1;
    power_held = 1;
    __sync_synchronize();
    return 0;
}

void x70_ota_update_power_release(void)
{
    if (!power_held) return;
    power_held = 0;
    FM_PowerHold_give();
}

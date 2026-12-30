#include "x70mod.h"

extern int ui_sys_stop_timer(int handle);
extern void auto_power_off_timer_update(void);

void FM_PowerHold__cancelTimer(void)
{
    (void)ui_sys_stop_timer(3);
}

void FM_PowerHold__restartTimer(void)
{
    auto_power_off_timer_update();
}

#include "x70mod.h"

extern void ui_cancel_timer3(void);
extern void ui_restart_timer3_from_settings(void);

void FM_PowerHold__cancelTimer(void)
{
    ui_cancel_timer3();
}

void FM_PowerHold__restartTimer(void)
{
    ui_restart_timer3_from_settings();
}

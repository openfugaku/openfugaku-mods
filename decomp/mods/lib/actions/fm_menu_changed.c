#include "fm_menu_events.h"

void (*FM_MenuChanged_actions)(void);

void FM_MenuChanged_emit(void)
{
    FM_Menu_advanceRevision();
    FM_Event_dispatchState(__start_fm_ev_FM_MenuChanged, __stop_fm_ev_FM_MenuChanged);
    if (FM_MenuChanged_actions) FM_MenuChanged_actions();
}

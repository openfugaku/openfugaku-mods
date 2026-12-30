#ifndef FM_MENU_BACK_H
#define FM_MENU_BACK_H

#include "fm_event.h"
#include "fm_menu.h"

/* A view or a command left its page (FM_Menu_back). Each interface that can
 * show the menu subscribes, and the one showing it goes back, on its own task. */
FM_NOTICE_EVENT(FM_MenuBack, FM_EVENT_TASK, "none", 0, 0);

#endif

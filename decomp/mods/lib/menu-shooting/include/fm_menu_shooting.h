#ifndef FM_MENU_SHOOTING_H
#define FM_MENU_SHOOTING_H

#include "fm_event.h"

/* The shooting menu's child and record tables are bound and ready for mods
 * that adjust stock rows. Emitted on the boot stack after x70_menu_bind. */
FM_NOTICE_EVENT(FM_MenuShootingBound, FM_EVENT_PROVIDER_STARTUP, "provider startup context", 0, 0);

#endif

#ifndef FM_MENU_EVENTS_H
#define FM_MENU_EVENTS_H

#include "fm_event.h"
#include "fm_menu_revision.h"

/* The one change event of the action and menu tree layers. A provider emits
 * it after the new state can be read; it advances the revision before
 * notifying readers.
 *
 * The declared actions' provider emits it after an apply and when a mod's
 * settings change. A mod that changes a declared value itself, finishes
 * work an action reported as busy, or changes what its computed rows are,
 * calls FM_MenuChanged_emit() once the new state can be read. */
FM_NOTICE_EVENT(FM_MenuChanged, FM_EVENT_TASK, "emitter locks", 0, 0);

/* What lib/actions runs after the event's subscribers, once its declared
 * actions are published (FM_ActionsPublishDeclared): its own observers. */
extern void (*FM_MenuChanged_actions)(void);

#endif

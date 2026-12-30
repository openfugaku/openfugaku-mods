#ifndef FM_MENU_BODY_H
#define FM_MENU_BODY_H

#include "fm_menu.h"
#include <stdbool.h>

/* The selected body publishes its tree when its rows are ready to read.
 * A publication invalidates placements and outstanding menu references. */
void FM_MenuBody_publish(void);
enum FM_Result FM_MenuBody_getNode(FM_MenuId id, struct FM_MenuNode *out);
FM_MenuId FM_MenuBody_getChildId(FM_MenuId parent, int index);
FM_MenuId FM_MenuBody_getParentId(FM_MenuId id);
FM_MenuId FM_MenuBody_getRootId(void);
void FM_MenuBody_enter(FM_MenuId id);
void FM_MenuBody_leave(FM_MenuId id);

/* Only bodies with a stock occurrence catalog implement these. */
const char *FM_MenuBody_stockReference(FM_MenuId id);
FM_MenuId FM_MenuBody_stockNamed(const char *reference);
bool FM_MenuBody_stockPinnable(FM_MenuId id);

#endif

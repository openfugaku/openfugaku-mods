#ifndef FM_MENU_REVISION_H
#define FM_MENU_REVISION_H

#include <stdbool.h>
#include <stdint.h>

typedef uint32_t FM_MenuRevision;

/* The action and menu providers publish a new revision after making a
 * change readable, before notifying presenters. */
FM_MenuRevision FM_Menu_revision(void);
/* Check after reading a target, before handing it to an operation. */
bool FM_Menu_isCurrent(FM_MenuRevision revision);
void FM_Menu_advanceRevision(void);

/* Reserve selection in the supplied revision. A successful begin must be
 * paired with end. End validates the captured target against publication
 * and releases the reservation before the caller invokes its operation. */
bool FM_Menu_beginSelection(FM_MenuRevision revision);
bool FM_Menu_endSelection(FM_MenuRevision revision);

#endif

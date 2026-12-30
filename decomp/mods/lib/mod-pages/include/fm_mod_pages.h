/* Pages of a mod's own over the camera's screen, such as Focalized UI's menu.
 *
 * The camera does not know of them: over the live view its own state stays the one of the live view,
 * and its keys go to the page. A feature that acts by itself while the user shoots listens here and
 * treats such a page as the camera's own menu. Nobody emits it in a build without such pages. */
#ifndef FM_MOD_PAGES_H
#define FM_MOD_PAGES_H

#include <stdbool.h>

#include "fm_event.h"

/* up: a page covers the screen from now on. Emitted when that changes, on the task that opens or
 * closes the page. */
struct FM_ModPageChanged { bool up; };
FM_EVENT(FM_ModPageChanged, FM_EVENT_TASK, "none", 0, 0);

#endif

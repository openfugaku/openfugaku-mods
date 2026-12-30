/* The menu tree's one change event: the shown node lays out again, which
 * reads the tree and the actions again. */
#include "MenuStack.h"
#include "fm_event.h"
#include "fm_menu_events.h"

FM_ON(FM_MenuChanged, Focalized_MenuStack_changed);

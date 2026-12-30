/* FUJIMOD SET-UP's state changed. The page's rows, texts and views all read
 * it, so the menu reads the page again. */
#include "fm_menu_events.h"
#include "fm_setup.h"

static void FM_SetupPage_stateChanged(void)
{
    FM_MenuChanged_emit();
}
FM_ON(FM_SetupChanged, FM_SetupPage_stateChanged);

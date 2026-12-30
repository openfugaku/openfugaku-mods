/* A mod's settings changed outside an action's own apply (read from the SD
 * card, a recipe loaded): whatever shows the actions reads them again. */
#include "fm_menu_events.h"
#include "fm_settings_changed.h"

static void FM_ModAction_settingsChanged(const struct FM_SettingsChanged *change)
{
    (void)change;
    FM_MenuChanged_emit();
}
FM_ON(FM_SettingsChanged, FM_ModAction_settingsChanged);

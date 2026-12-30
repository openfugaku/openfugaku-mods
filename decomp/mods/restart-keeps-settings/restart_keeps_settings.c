/* A USB restart keeps the stock settings, as turning POWER off and on does. */
#include "fm_event.h"
#include "fm_restart_settings.h"

static void keep(void)
{
    FM_RestartSettingsKeep();
}
FM_ON(FM_BootSettings, keep);

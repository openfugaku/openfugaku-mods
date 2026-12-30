#include "fm_event.h"
#include "rows_x70_110.h"
#include "api.h"
#include "menu_writes_x70_110.h"
#include "session_internal.h"
#include "session_platform.h"
#include "../lib/menu/include/x70_menu.h"

/* Stock C_MENU's record-parameter transaction saves the electronic zoom
 * snapshot (0x0103eb9c), then publishes focus preferences (0x0104bd54).
 * These routines own the indexed zoom, aperture and optical-zoom writes. */
void Focalized_menuPublishRecord_x70_110(void)
{
    ui_save_electronic_zoom_setting2c6_and_snapshot888();
    ui_apply_record_focus_preferences();
}

void Focalized_menuCancelRecord_x70_110(void)
{
    ui_reset_and_save_electronic_zoom_position(1);
    Focalized_menuPublishRecord_x70_110();
}

static int exposure_compensation;
static void setting_applied(unsigned int generation)
{
    int current = ui_setting_get_current_profile_value_forward(Focalized_exposureSettings_x70_110[0], 0);
    int changed = current != exposure_compensation;
    (void)generation;
    exposure_compensation = current;
    /* The physical dial remains stock-owned while GL retains C_MENU.
     * Its setter has completed before lib/menu sends this notification. */
    if (changed && Focalized_sessionAppOpen())
        Focalized_menuPublishRecord_x70_110();
}

static void initialize_menu_writes(void)
{
    exposure_compensation = ui_setting_get_current_profile_value_forward(Focalized_exposureSettings_x70_110[0], 0);
    x70_settings_generation_observe(setting_applied);
}
FM_ON(FM_BootScreenOn, initialize_menu_writes);

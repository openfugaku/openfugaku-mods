#include "settings_workspace_pool.h"
#include "fm_graphics_pool.h"

int FM_SettingsWorkspace_ready(void) { return FM_graphics_pool_ready(); }
void *FM_SettingsWorkspace_take(unsigned int bytes) { return FM_graphics_pool_data(bytes); }

/* Owners registered before FM_BootScreenOn start reading with it. */
#define FM_SETTINGS_PART
#include "fm_event.h"
#include "../include/x70_settings.h"

FM_ON(FM_BootScreenOn, x70_settings_screen_on);

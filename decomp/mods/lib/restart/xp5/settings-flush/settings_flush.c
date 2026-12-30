#include "fm_event.h"
#include "fm_settings_flush.h"
#include "../../include/fm_camera_restart.h"

static int flush(void) { return FM_NativeSettingsFlush(FM_SETTINGS_FLUSH_RESTART); }

static void register_flush(void) { (void)FM_CameraRestart_setFlush(flush); }
FM_ON(FM_BootSettings, register_flush);

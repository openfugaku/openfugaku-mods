#include "fm_camera_config.h"

uint8_t FM_CameraConfig_applied(uint32_t offset) { return FM_CameraConfig_read(offset); }

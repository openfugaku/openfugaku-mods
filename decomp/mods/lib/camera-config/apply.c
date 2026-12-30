#include "fm_camera_config.h"
#include "fm_camera_config_save.h"

void FM_CameraConfig_apply(uint32_t offset, uint8_t value)
{
    int save = FM_CameraConfig_canSave();
    if (save && FM_CameraConfig_read(offset) == value)
        return;
    FM_CameraConfig_set(offset, value);
    if (save)
        FM_CameraConfig_save(offset);
}

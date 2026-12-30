#include "../../include/fm_camera_config.h"

#include "../../include/fm_camera_config_save.h"

extern void configuration_flush_storage(unsigned int offset, unsigned int length);

int FM_CameraConfig_canSave(void) { return 1; }

void FM_CameraConfig_save(uint32_t offset)
{
    configuration_flush_storage(offset, 1);
}

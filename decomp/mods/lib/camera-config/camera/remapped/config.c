#include "../../include/fm_camera_config.h"

extern unsigned char read_cfgdata_byte(unsigned int offset);

uint8_t FM_CameraConfig_read(uint32_t offset)
{
    return read_cfgdata_byte(offset);
}

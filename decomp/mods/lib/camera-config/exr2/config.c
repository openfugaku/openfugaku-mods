#include "../include/fm_camera_config.h"

extern unsigned char xt1_cfgdata_read_byte_direct(unsigned int offset);

uint8_t FM_CameraConfig_read(uint32_t offset)
{
    return xt1_cfgdata_read_byte_direct(offset);
}

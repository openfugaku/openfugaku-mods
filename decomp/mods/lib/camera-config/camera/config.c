#include "../include/fm_camera_config.h"

extern void write_cfgdata_byte_ram(unsigned int offset, unsigned int value);

void FM_CameraConfig_set(uint32_t offset, uint8_t value)
{
    write_cfgdata_byte_ram(offset, value);
}

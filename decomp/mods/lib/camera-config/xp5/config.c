#include "../include/fm_camera_config.h"

extern uint32_t config_read_byte(uint32_t key);
extern void config_write_byte(uint32_t key, uint32_t value);

uint8_t FM_CameraConfig_read(uint32_t offset)
{
    return (uint8_t)config_read_byte(offset);
}

void FM_CameraConfig_set(uint32_t offset, uint8_t value)
{
    config_write_byte(offset, value);
}

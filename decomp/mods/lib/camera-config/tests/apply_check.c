#include "fm_camera_config.h"
#include "fm_camera_config_save.h"
#include "fm_usb_debug.h"
#include <assert.h>

static int persistent, reads, writes, saves;
static uint8_t current;

int FM_CameraConfig_canSave(void) { return persistent; }

uint8_t FM_CameraConfig_read(uint32_t offset)
{
    assert(offset == 0xf7);
    ++reads;
    return current;
}

void FM_CameraConfig_set(uint32_t offset, uint8_t value)
{
    assert(offset == 0xf7);
    current = value;
    ++writes;
}

void FM_CameraConfig_save(uint32_t offset)
{
    assert(persistent && offset == 0xf7 && writes == saves + 1);
    ++saves;
}

int main(void)
{
    persistent = 1;
    current = 0xa6;
    assert(FM_UsbDebug_read() == 0xa6);
    FM_UsbDebug_apply(0);
    FM_UsbDebug_apply(1);
    FM_UsbDebug_apply(1);
    FM_UsbDebug_apply(2);
    assert(current == 1 && reads == 4 && writes == 2 && saves == 2);
    persistent = 0;
    FM_UsbDebug_apply(1);
    FM_UsbDebug_apply(0);
    assert(current == 0 && reads == 4 && writes == 4 && saves == 2);
    return 0;
}

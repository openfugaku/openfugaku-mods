#include "fm_usb_debug.h"
#include "fm_camera_config.h"

void FM_UsbDebug_apply(unsigned int enabled)
{
    if (enabled <= 1)
        FM_CameraConfig_apply(USB_DEBUG_CONFIG, (uint8_t)enabled);
}

#include "fm_usb_debug.h"
#include "fm_camera_config.h"

unsigned int FM_UsbDebug_read(void)
{
    return FM_CameraConfig_applied(USB_DEBUG_CONFIG);
}

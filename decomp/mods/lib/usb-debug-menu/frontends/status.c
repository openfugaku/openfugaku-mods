#include "fm_fujimod_page.h"
#include "fm_usb_debug.h"

int FM_UsbDebug_attachStatus(void)
{
    static const uint16_t title[] = u"FUJIMOD";
    static const uint16_t status[] = u"USB DEBUG: ON";
    static const uint16_t *const captions[] = {title, status};

    return FM_UsbDebug_read() ? FM_FujimodPage_attach(captions) : -1;
}

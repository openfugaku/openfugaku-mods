/* The USB debugging choice while a USB cable is in, on a body whose target names stock's cable
 * handler (usb_cable_state and usb_cable_debug_config_call).
 *
 * Stock asks for the value each time the cable goes in or comes out, and what it does at the
 * unplug must fit what it started at the plug (X-S10 3.11, usb_cable_state_change 0x022f8a08):
 * - 1 at the plug starts the debug device, and only 1 at the unplug stops it;
 * - 0 at the plug starts the card reader or tether connection and tells stock's UI "cable in",
 *   and only 0 at the unplug tells the UI "cable out".
 * With the value changed in between, the end of the connection was never handled.
 *
 * So the question at the unplug is answered with the value the connection began with, whoever
 * changed the byte since. A choice made in the row with a cable in waits for that unplug, and the
 * connection that is up keeps the value it runs with; the row shows the choice meanwhile.
 *
 * The row runs in the UI task and the handler in the USB task, perhaps on another core. The
 * handler stores usb_cable_state before it asks. The row first says that a choice waits and then
 * looks at the cable, so either the row sees the cable or the handler sees the choice; when both
 * do, both store the same value. */
#include "x70mod.h"
#include "../../include/fm_camera_config.h"

enum { USB_DEBUG_CONFIG = 0xf7 };

extern volatile uint8_t usb_cable_state;            /* 1 while a cable is in, whatever connection it became */
extern const char usb_cable_debug_config_call[];    /* the handler's first read of the value, one bl */

static volatile uint8_t choice, choice_waits;
static uint8_t connection;                          /* the value the last plug was answered with */

static void take_choice(void)
{
    if (!choice_waits)
        return;
    FM_CameraConfig_set(USB_DEBUG_CONFIG, choice);
    choice_waits = 0;
}

uint8_t FM_CameraConfig_applied(uint32_t offset)
{
    return offset == USB_DEBUG_CONFIG && choice_waits ? choice : FM_CameraConfig_read(offset);
}

void FM_CameraConfig_apply(uint32_t offset, uint8_t value)
{
    if (offset != USB_DEBUG_CONFIG) {
        FM_CameraConfig_set(offset, value);
        return;
    }
    choice = value;
    choice_waits = 1;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!usb_cable_state)
        take_choice();
}

static unsigned char cable_changed(unsigned int offset)
{
    uint8_t began = connection;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    take_choice();
    if (!usb_cable_state)
        return began;
    connection = FM_CameraConfig_read(offset);
    return connection;
}
FM_HOOK_BL(usb_cable_debug_config_call, cable_changed);

/* Host checks of a choice made with a USB cable in (../usb_cable.c): stock's cable handler and the row in every order. `plug` and `unplug` do what the
 * handler does first: store the cable, then ask for USB debugging through the hooked call. */
#include <stdio.h>
#include <stdlib.h>

#include "../usb_cable.c"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

volatile uint8_t usb_cable_state;
static uint8_t stored;                  /* configuration value 0xF7 in the running camera */

uint8_t FM_CameraConfig_read(uint32_t offset) { CHECK(offset == USB_DEBUG_CONFIG); return stored; }
void FM_CameraConfig_set(uint32_t offset, uint8_t value) { CHECK(offset == USB_DEBUG_CONFIG); stored = value; }

static unsigned int plug(void) { usb_cable_state = 1; return cable_changed(USB_DEBUG_CONFIG); }
static unsigned int unplug(void) { usb_cable_state = 0; return cable_changed(USB_DEBUG_CONFIG); }

int main(void)
{
    unsigned int from, to;

    for (from = 0; from < 2; ++from) {
        to = !from;
        /* No cable: stored at once, and the next connection is the chosen one. */
        FM_CameraConfig_apply(USB_DEBUG_CONFIG, (uint8_t)from);
        CHECK(stored == from && FM_CameraConfig_applied(USB_DEBUG_CONFIG) == from);
        CHECK(plug() == from);
        /* A cable in: the connection keeps its value to the end, and the row shows the choice. */
        FM_CameraConfig_apply(USB_DEBUG_CONFIG, (uint8_t)to);
        CHECK(stored == from && FM_CameraConfig_applied(USB_DEBUG_CONFIG) == to);
        CHECK(unplug() == from);
        CHECK(stored == to && FM_CameraConfig_applied(USB_DEBUG_CONFIG) == to && !choice_waits);
        CHECK(plug() == to);
        /* Changed and changed back. */
        FM_CameraConfig_apply(USB_DEBUG_CONFIG, (uint8_t)from);
        FM_CameraConfig_apply(USB_DEBUG_CONFIG, (uint8_t)to);
        CHECK(unplug() == to && stored == to);

        /* A choice between the handler's two steps. At the unplug it is stored at once, and the handler still gets
         * the value the connection began with; at the plug it is this connection's or waits, and never half. */
        CHECK(plug() == to);
        usb_cable_state = 0;
        FM_CameraConfig_apply(USB_DEBUG_CONFIG, (uint8_t)from);
        CHECK(cable_changed(USB_DEBUG_CONFIG) == to && stored == from);
        usb_cable_state = 1;
        FM_CameraConfig_apply(USB_DEBUG_CONFIG, (uint8_t)to);
        CHECK(cable_changed(USB_DEBUG_CONFIG) == to && stored == to);
        CHECK(unplug() == to);

        /* The byte written by something else during a connection. */
        CHECK(plug() == to);
        stored = (uint8_t)from;
        CHECK(unplug() == to && stored == from);
    }
    /* The service value of an unchanged camera passes through. */
    stored = 3;
    CHECK(plug() == 3 && unplug() == 3 && stored == 3);
    return 0;
}

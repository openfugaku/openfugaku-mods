#include "api.h"
#include "x70_uilib_callback.h"
#include "settings/configuration_snapshot.h"
#include "platform/osal/dispatch_channel_messages.h"

int x70_uilib_post(void (*callback)(void))
{
    /* overlay_dispatch_event_word action 0x3000 consumes this copied packet
     * on UILIB. It does not depend on a menu, redraw, or graphics context. */
    struct {
        unsigned short event;
        unsigned char sequence, reserved;
        unsigned int bytes;
        void (*callback)(void);
        unsigned int unused;
    } payload = {0x3000u, 0, 0, 4, callback, 0};
    struct configuration_message request;
    if (!callback) return -22;
    request.type = 0x3100u;
    request.task = dispatch_current_task();
    request.category = 0x21u;
    request.length = sizeof payload;
    request.data = &payload;
    return dispatch_send_message(0x21u, &request);
}

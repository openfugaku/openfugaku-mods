#include "api.h"
#include "dispatch.h"
#include "x70_uilib_callback.h"
#include <stddef.h>

struct configuration_message {
    union {
        struct {
            uint16_t type;
            uint8_t task;
            uint8_t category;
            uint32_t length;
            const void *data;
        } narrow;
        struct {
            uint16_t type;
            uint16_t task;
            uint16_t category;
            uint32_t length;
            const void *data;
        } wide;
    };
};

_Static_assert(offsetof(struct configuration_message, narrow.category) == 3 &&
               offsetof(struct configuration_message, narrow.length) == 4 &&
               offsetof(struct configuration_message, narrow.data) == 8, "narrow stock layout");
_Static_assert(offsetof(struct configuration_message, wide.category) == 4 &&
               offsetof(struct configuration_message, wide.length) == 8 &&
               offsetof(struct configuration_message, wide.data) == 16, "wide stock layout");

int x70_uilib_post(void (*callback)(void))
{
    struct {
        unsigned short event;
        unsigned char sequence, reserved;
        unsigned int unused_4;
        unsigned char source; /* nonzero selects the remapped-event path */
        unsigned char reserved_9[3];
        unsigned int unused_c;
        void (*callback)(void);
        unsigned long long unused_18;
    } payload = {0x3000u, 0, 0, 0, 0, {0}, 0, callback, 0};
    struct configuration_message request = {0};
    _Static_assert(sizeof payload == 0x20, "stock overlay payload length");
    _Static_assert(__builtin_offsetof(__typeof__(payload), callback) == 0x10,
                   "overlay reads the callback at payload + 0x10");
    if (!callback) return -22;
    if (overlay_unit_wait_loaded(fm_uilib_dispatch.unit, 0) != 0) return -11;
    int task = dispatch_current_task();
    if (fm_uilib_dispatch.wide_fields) {
        request.wide.type = fm_uilib_dispatch.message;
        request.wide.task = (uint16_t)task;
        request.wide.category = fm_uilib_dispatch.channel;
        request.wide.length = sizeof payload;
        request.wide.data = &payload;
    } else {
        request.narrow.type = fm_uilib_dispatch.message;
        request.narrow.task = (uint8_t)task;
        request.narrow.category = (uint8_t)fm_uilib_dispatch.channel;
        request.narrow.length = sizeof payload;
        request.narrow.data = &payload;
    }
    return dispatch_send_message(fm_uilib_dispatch.channel, &request);
}

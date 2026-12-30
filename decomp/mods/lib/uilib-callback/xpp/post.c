#include <stdint.h>

#include "x70_uilib_callback.h"
#include "xpp_stock_entry.h"

#if defined(__arm__)
#include "gen/uilib_callback_target.generated.h"
#endif

/* The stock UILIB dispatcher copies the payload before returning and runs the
 * callback on its own task after the target's no-op event action. A target
 * whose source field is zero sends as the current native task. */
_Static_assert(UILIB_CALLBACK_UILIB_QUEUE <= 0xffu, "queue must fit the stock descriptor");
_Static_assert(UILIB_CALLBACK_UILIB_COMMAND <= 0xffffu, "command must fit the stock descriptor");
_Static_assert(UILIB_CALLBACK_UILIB_SOURCE <= 0xffu, "source must fit the stock descriptor");

struct uilib_message {
    unsigned short command;
    unsigned char source;
    unsigned char queue;
    unsigned int bytes;
    const void *payload;
};

#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(struct uilib_message) == 12, "native descriptor layout");
#endif

extern int uilib_message_send(unsigned int queue, const struct uilib_message *message);
#if UILIB_CALLBACK_UILIB_SOURCE == 0
extern unsigned int dispatch_current_task(void);
#endif

int x70_uilib_post(void (*callback)(void))
{
    callback = XPP_STOCK_ENTRY(callback);
    if (!callback) return -22;
#if UILIB_CALLBACK_UILIB_SOURCE == 0
    const unsigned char source = (unsigned char)dispatch_current_task();
    if (!source) return -22;
#else
    const unsigned char source = UILIB_CALLBACK_UILIB_SOURCE;
#endif
    const unsigned int payload[4] = {
        UILIB_CALLBACK_UILIB_NOOP_EVENT, 1u, (unsigned int)(uintptr_t)callback, 0u,
    };
    const struct uilib_message message = {
        UILIB_CALLBACK_UILIB_COMMAND, source, UILIB_CALLBACK_UILIB_QUEUE, sizeof payload, payload,
    };
    return uilib_message_send(UILIB_CALLBACK_UILIB_QUEUE, &message);
}

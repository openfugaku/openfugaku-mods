/* Drop a still's JPEG request before it starts, as stock ends one that failed (metadata_async_completed, result -1).
 * A still pass gives core 1 rows of the plane only because this exists: a core 1 that stops inside a band may write the
 * plane later, so that still must never reach the encoder. Every body that links lib/still-passes links this file; a
 * body without one of its stock functions does not build. */
#include <stdbool.h>
#include "x70mod.h"
#include "media/metadata.h"
#include "still_capture.h"
#include "gen/still_passes_exr2_target.generated.h"

struct MessageRequest;
void message_request_unregister(struct MessageRequest *request);
void diagnostic_report_command_event(int group, int code);
int dispatch_signal_reserved_wait(unsigned int id);

/* The semaphore metadata_start_compression took, located from the body's start and completion (STILL_ENCODE).
 * 0 names no kernel object: on such a body (X20) the start takes none and its completion gives none back. */
#define ENCODE_SEMAPHORE STILL_PASSES_EXR2_STILL_ENCODE_SEMAPHORE

void FM_StillRejectEncode(struct metadata_async_event *event)
{
    void (*callback)(int) = event->state_1c->callback_20;
    event->busy_0c = 0;
    diagnostic_report_command_event(1, 0x80);
    /* No channel was acquired yet, so only the registration and any semaphore are given back. */
    message_request_unregister((struct MessageRequest *)event);
    if (callback)
        callback(-1);
    if (ENCODE_SEMAPHORE)
        dispatch_signal_reserved_wait(ENCODE_SEMAPHORE);
}

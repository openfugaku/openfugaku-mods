/* Delete one file with stock's own request. */
#include <string.h>
#include "../../include/fm_cardio_provider.h"
#include "../../include/fm_cardio_callbacks.h"
#include "../include/fm_cardio_exr2.h"
#include "x70mod.h"
#include "api.h"
#include "cardio_delete_target.h"
#include "x70_lifetime.h"

/* Stock reads the payload later, so it is owned until the callback: one per
 * bank, so a late request of an abandoned job keeps its own. */
static X70_SHARED struct {
    FM_CardioStatusCallback callback;
    char path[48];
    unsigned int reserved;
} requests[FM_CARDIO_BANKS];

#define FM_CARDIO_DELIVER(bank, step, a, b) do { step(bank, a, b); x70_callback_returned(); } while (0)
FM_CARDIO_STATUS_CALLBACKS(FM_cardioExr2Deleted, FM_CardioStep_answered);

void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{
    struct {
        unsigned short code;
        unsigned char category, length;
        unsigned int size, payload;
    } message;
    volatile unsigned char *context = (volatile unsigned char *)FM_CARDIO_EXR2_CONTEXT;
    int status = storage_check_media_ready(0);
    if (!status && !context) status = 2;
    if (status) { FM_CardioQueue_finish(job, status); return; }
    /* Stock clears the cancellation flag before it queues a deletion.
     * Otherwise the executor can skip the unlink and still report success. */
    context[FUJIMOD_CARDIO_DELETE_CANCEL_OFFSET] = 0;
    memset(&requests[bank], 0, sizeof requests[bank]);
    requests[bank].callback = FM_cardioExr2Deleted[bank];
    strcpy(requests[bank].path, path);
    message.code = 0x2c0a;
    message.category = (unsigned char)dispatch_current_task();
    message.length = 0x69;
    message.size = sizeof requests[bank];
    message.payload = (unsigned int)&requests[bank];
    x70_callback_issued();
    status = storage_send_request_packet((struct StorageCommand *)&message);
    if (status) { x70_callback_returned(); FM_CardioQueue_finish(job, status); }
}

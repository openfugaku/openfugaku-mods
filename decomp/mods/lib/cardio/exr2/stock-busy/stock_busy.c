/* Stock acquires one completion token before it queues a path-transfer request
 * and holds it through close. The context bytes mark a pending refresh, scan
 * and format. */
#include "../../include/fm_cardio.h"
#include "../include/fm_cardio_exr2.h"

extern const volatile unsigned int completion_token_slots[16];
unsigned int storage_lookup_handle_mapping(unsigned int handle);
void storage_release_handle_mapping(unsigned int handle);
void storage_release_completion_token(unsigned int token);

static int stock_busy(unsigned int own)
{
    const volatile unsigned char *context = (const volatile unsigned char *)FM_CARDIO_EXR2_CONTEXT;
    unsigned int i;

    for (i = 0; i < 16; i++) {
        unsigned int token = completion_token_slots[i];
        if (token && token != own)
            return 1;
    }
    return context && (context[0x1f6] || context[0x1f7] || context[0x1f8]);
}

int FM_Cardio_stockBusy(void)
{
    return stock_busy(0);
}

/* An open session holds a token of its own. */
int FM_Cardio_stockBusyBesides(const struct FM_CardioJob *job)
{
    return stock_busy(FM_Cardio_streamOpen(job) ? (unsigned int)job->handle : 0);
}

/* Stock gives a file's token and handle back only when the file is closed. A
 * file that was open when its storage session ended is never closed: the same
 * slot may hold a file of the next session. Its token would keep stock busy
 * for good. */
void FM_CardioExr2_releaseEndedFiles(void)
{
    unsigned int i;

    for (i = 0; i < 16; i++) {
        const unsigned int token = completion_token_slots[i];
        if (!storage_lookup_handle_mapping(token))
            continue;
        storage_release_handle_mapping(token);
        storage_release_completion_token(token);
    }
}

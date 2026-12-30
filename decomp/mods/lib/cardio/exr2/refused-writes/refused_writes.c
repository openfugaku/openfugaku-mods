/* EXR II: writes that stock gave up on and reported as done. */
#include "../../include/fm_cardio_provider.h"
#include "x70mod.h"
#include "fm_hook.h"

/* Stock tries a failed SD card write three more times. After the last one,
 * sdhc_retry_data_transfer returns whether the SD card is ready, which it
 * usually is, so the caller sees success. Every SD card write goes through
 * this one call, in the task that runs the storage request and before that
 * request's callback. The result is passed on unchanged. */
#define ATTEMPTS 3

int sdhc_retry_data_transfer(unsigned int *response, unsigned int page, int count, int bytes, void *buffer,
                             int write, int addressing);
int sdhc_write_data_pages(unsigned int *response, unsigned int page, int bytes, const void *buffer);

X70_SHARED static volatile unsigned int refused_writes;
X70_SHARED static unsigned int attempts;

static int retried_write(unsigned int *response, unsigned int page, int bytes, const void *buffer)
{
    const int status = sdhc_write_data_pages(response, page, bytes, buffer);
    if (!status)
        attempts = 0;
    else if (++attempts == ATTEMPTS) {
        attempts = 0;
        ++refused_writes;
    }
    return status;
}
FM_HOOK_CALL(sdhc_retry_data_transfer, sdhc_write_data_pages, 1, retried_write);

unsigned int FM_CardioProvider_refusedWrites(void) { return refused_writes; }

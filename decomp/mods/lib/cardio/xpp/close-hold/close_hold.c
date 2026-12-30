/* Holds stock's unmount of the SD card at a power-off until a write of ours that has begun has ended.
 *
 * The unmount neither writes back nor closes an open file. Between a write and its close the SD card holds the new
 * text with the old length, so a longer SETTINGS.JSN would lose its last sections. Stock's SD card task sends the
 * unmount to the media task and then waits for its answer, up to 60 s; it holds nothing a request needs. It waits here
 * first, in short sleeps, so the media task goes on with the write. Without a write there is no wait. */
#include "../../include/fm_cardio.h"
#include "x70mod.h"

extern const char sd_monitor_unmount_call[];     /* one bl sd_monitor_unmount, in stock's SD card task at a power-off */
void sd_monitor_unmount(int slot);
int dispatch_delay_request(int milliseconds);
int dispatch_elapsed_milliseconds(int start_ticks);

/* A request without an answer must not keep the camera on. */
#define LIMIT_MS 1000u
#define RECHECK_MS 10

X70_SHARED static volatile int closing;

static int writing(void)
{
    const struct FM_CardioJob *job;
    __sync_synchronize();
    job = FM_cardioActive;
    return job && job->state == FM_CARDIO_BUSY &&
        (job->op == FM_CARDIO_WRITE || job->op == FM_CARDIO_WRITE_AT || job->op == FM_CARDIO_STREAM_WRITE);
}

/* An open for writing asks once its job is active, and the hold looks for a job once `closing` is set: one of the two
 * sees the other, so no write begins between the last look and the unmount. After it stock refuses every request. */
int FM_CardioXpp_closing(void)
{
    __sync_synchronize();
    return closing;
}

static void hold_unmount(int slot)
{
    const unsigned int since = (unsigned int)dispatch_elapsed_milliseconds(0);
    for (;;) {
        if (!writing()) {
            closing = 1;
            if (!writing()) break;      /* writing() begins with a barrier */
            closing = 0;
        }
        if ((unsigned int)dispatch_elapsed_milliseconds(0) - since >= LIMIT_MS) break;
        (void)dispatch_delay_request(RECHECK_MS);
    }
    closing = 1;
    __sync_synchronize();
    sd_monitor_unmount(slot);
    closing = 0;
}
FM_HOOK_BL(sd_monitor_unmount_call, hold_unmount);

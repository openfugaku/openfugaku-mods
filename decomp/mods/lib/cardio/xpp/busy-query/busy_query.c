#include "../../include/fm_cardio.h"
#include "x70mod.h"

/* The stock-busy answer alone, for a body that has located the media task's words but not the rest of the
 * stock gate (requests held back, a pending format, the execution gate). No job's start waits on it; a caller
 * asks before it submits. Busy while one of the 16 open-file completion tokens is taken (a photo being saved
 * holds one from its open request to its close, and so does a cardio job), while the media task is inside a
 * request, and for XPP_CARDIO_MEDIA_QUIET_MS after the media task last took one. */
int dispatch_elapsed_milliseconds(int start_ticks);

int FM_Cardio_stockBusy(void)
{
    const volatile unsigned int *tokens = (const volatile unsigned int *)XPP_CARDIO_STOCK_TOKENS;
    int i;
    for (i = 0; i < 16; i++)
        if (tokens[i])
            return 1;
    if (*(const volatile unsigned int *)XPP_CARDIO_MEDIA_BUSY)
        return 1;
    return dispatch_elapsed_milliseconds((int)*(const volatile unsigned int *)XPP_CARDIO_MEDIA_LAST) <
           XPP_CARDIO_MEDIA_QUIET_MS;
}

/* The tokens do not say whose they are: a caller with a job in flight reads busy. */
int FM_Cardio_stockBusyBesides(const struct FM_CardioJob *job)
{
    (void)job;
    return FM_Cardio_stockBusy();
}

#include "x70_lifetime.h"
#include "../../include/target/fm_frame_preview_hold.h"

/* The retreat through lib/lifetime (X-E5): while the preview holds its lease,
 * the SD card loader's guard asks `stop` before it rolls the hooks back and
 * waits while it answers busy. */
static int handle;
static int (*drain)(void);

static int stop(void *context)
{
    (void)context;
    if (drain())
        return X70_LIFETIME_BUSY;
    handle = 0;  /* the registry drops an entry whose stop answered 0 */
    return 0;
}

int FM_FramePreviewXp5_holdTake(int (*stop_preview)(void))
{
    drain = stop_preview;
    int taken = x70_lifetime_hold(stop, 0);
    handle = taken > 0 ? taken : 0;
    return handle != 0;
}

void FM_FramePreviewXp5_holdRelease(void)
{
    if (handle)
        x70_lifetime_release(handle);
    handle = 0;
}

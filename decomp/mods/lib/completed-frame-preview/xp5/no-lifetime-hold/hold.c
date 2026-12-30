#include "../../include/target/fm_frame_preview_hold.h"

/* A body without lib/lifetime (GFX100RF): its loader stops the preview through
 * FM_FramePreview_stop_requested and waits for FM_FramePreview_status, so the
 * hold is always granted and holds nothing. */
int FM_FramePreviewXp5_holdTake(int (*stop)(void))
{
    (void)stop;
    return 1;
}

void FM_FramePreviewXp5_holdRelease(void)
{
}
